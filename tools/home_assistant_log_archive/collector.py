#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later
"""Home Assistant resident, bounded RadPro log archive; no serial dependency.

The collector polls the bridge's HTTP endpoints (``/logs.json``, ``/device.json``,
``/bridge.json``, ``/diagnostics/safecast.json`` and ``/diagnostics/crash.json``), appends the
results to size-bounded JSON Lines files below ``RADPRO_LOG_DIR`` and serves an index of the
archive on port 8099 (Home Assistant ingress). Progress is kept in ``status.json`` so a
restarted collector continues at the last log cursor.
"""
import datetime
import hashlib
import html
import http.server
import json
import os
import pathlib
import signal
import threading
import time
import urllib.error
import urllib.request

ROOT = pathlib.Path(os.environ.get('RADPRO_LOG_DIR', '/share/radpro-logs'))
ROOT.mkdir(parents=True, exist_ok=True)
# Files created from here on are readable by the add-on user only.
os.umask(0o077)
# Home Assistant writes the add-on options to /data/options.json; outside HA, use environment defaults.
OPTS = json.loads(pathlib.Path('/data/options.json').read_text()) if pathlib.Path('/data/options.json').exists() else {}
HOST = OPTS.get('bridge_host', os.environ.get('RADPRO_HOST', '192.168.1.40'))
# Poll interval in seconds; at least 2 s so the bridge's web server is never hammered.
INTERVAL = max(2, int(OPTS.get('interval_seconds', 5)))
BASE = 'http://' + HOST
STOP = threading.Event()
# Guards STATE and archive files between the poll loop and the HTTP handler threads.
LOCK = threading.Lock()
# A JSON Lines file rolls over once it reaches 4 MiB.
MAX_FILE = 4 * 1024 * 1024
# Oldest *.jsonl files are deleted once the archive exceeds 256 MiB in total.
MAX_TOTAL = 256 * 1024 * 1024
STATE_PATH = ROOT / 'status.json'
STATE = (
    json.loads(STATE_PATH.read_text())
    if STATE_PATH.exists()
    else {
        'cursor': 0,
        'lines_archived': 0,
        'outages': 0,
        'crashes_archived': 0,
        'buffer_gaps': 0,
        'start_epoch': time.time(),
        'soak_duration_seconds': 48 * 3600,
    }
)
STATE['process_starts'] = STATE.get('process_starts', 0) + 1
STATE['running'] = True
STATE['host'] = HOST
STATE['capture_type'] = 'Runtime logs over HTTP plus reboot-persistent panic records; not a raw serial stream.'


def stamp():
    """Return the current UTC time as an ISO 8601 string.

    Returns:
        Timestamp with millisecond precision and ``+00:00`` offset.
    """
    return datetime.datetime.now(datetime.timezone.utc).isoformat(timespec='milliseconds')


def persist():
    """Write STATE to ``status.json`` atomically, with a fresh heartbeat.

    Sets ``heartbeat_utc`` and ``heartbeat_epoch`` (seconds since the epoch), writes a
    temporary file and replaces ``status.json`` with it so readers never see a partial file.
    Callers must hold LOCK.

    Returns:
        None.
    """
    STATE['heartbeat_utc'] = stamp()
    STATE['heartbeat_epoch'] = time.time()
    tmp = ROOT / 'status.tmp'
    tmp.write_text(json.dumps(STATE, indent=2))
    os.replace(tmp, STATE_PATH)


def append(kind, rows):
    """Append rows to today's ``<kind>-<YYYYMMDD>-<ns>.jsonl`` file and enforce retention.

    The newest file of the day is reused until it reaches MAX_FILE bytes; then a new file named
    with ``time.time_ns()`` starts. Each row is written as one JSON line and fsynced. Afterwards
    the oldest ``*.jsonl`` files (by modification time) are deleted, never the file just
    written, until the archive is at most MAX_TOTAL bytes; each deletion increments
    ``STATE['retention_files_removed']``.

    Args:
        kind: File name prefix, for example ``'runtime'``, ``'events'`` or ``'telemetry'``.
        rows: Iterable of JSON-serializable objects.

    Returns:
        None.
    """
    day = datetime.datetime.now(datetime.timezone.utc).strftime('%Y%m%d')
    files = sorted(ROOT.glob(kind + '-' + day + '-*.jsonl'))
    if files and files[-1].stat().st_size < MAX_FILE:
        target = files[-1]
    else:
        target = ROOT / (kind + '-' + day + '-' + str(time.time_ns()) + '.jsonl')
    with target.open('a') as out:
        for row in rows:
            out.write(json.dumps(row, ensure_ascii=False) + '\n')
        out.flush()
        os.fsync(out.fileno())
    files = sorted(ROOT.glob('*.jsonl'), key=lambda f: f.stat().st_mtime)
    total = sum(f.stat().st_size for f in files)
    for old in files:
        if total <= MAX_TOTAL:
            break
        if old == target:
            continue
        size = old.stat().st_size
        old.unlink()
        total -= size
        STATE['retention_files_removed'] = STATE.get('retention_files_removed', 0) + 1


def event(name, **args):
    """Record a collector event in the ``events`` archive and print it to stdout.

    Args:
        name: Event name, for example ``'bridge_unreachable'``.
        **args: Additional JSON-serializable event fields.

    Returns:
        None.
    """
    append('events', [{'received_utc': stamp(), 'event': name, **args}])
    print(json.dumps({'event': name, **args}), flush=True)


def get(path):
    """Fetch a JSON document from the bridge.

    Blocks for at most 4 seconds per socket operation. Replies larger than 1 MiB are refused
    so a misbehaving endpoint cannot exhaust memory.

    Args:
        path: Request path including any query string, for example ``'/logs.json?after=12'``.

    Returns:
        The decoded JSON value.

    Raises:
        OSError: On connection failures, timeouts and HTTP error statuses (urllib.error.URLError
            and its subclass urllib.error.HTTPError).
        ValueError: If the reply exceeds 1 MiB or is not valid JSON.
    """
    with urllib.request.urlopen(BASE + path, timeout=4) as r:
        data = r.read(1024 * 1024 + 1)
        if len(data) > 1024 * 1024:
            raise ValueError('Response too large')
        return json.loads(data)


def poll():
    """Run one collection cycle against the bridge.

    Fetches log lines after ``STATE['cursor']``. A ``latest`` id below the cursor means the
    bridge restarted its log counter, so the whole buffer is fetched again. The bridge's
    ``reset`` flag (ring buffer overrun) or a batch shorter than the id range counts as a buffer
    gap. Every 60 s the device, bridge and Safecast diagnostics are archived as telemetry, and
    every 10 s ``/diagnostics/crash.json`` is checked; each distinct panic record is stored
    once as ``crash-<sha256>.json`` and boot id changes are recorded. Callers must hold LOCK.

    Returns:
        None.

    Raises:
        Exception: Any network, HTTP or parse error; the cursor is only advanced after the log
            batch was archived. A 404 from the crash endpoint is not an error.
    """
    old = int(STATE['cursor'])
    data = get('/logs.json?after=' + str(old))
    latest = int(data['latest'])
    reset = latest < old
    if reset:
        event('bridge_log_counter_reset', previous=old, latest=latest)
        STATE['boot_observations'] = STATE.get('boot_observations', 0) + 1
        data = get('/logs.json')
        latest = int(data['latest'])
    lines = data.get('lines', [])
    if int(data.get('returnedCount', len(lines))) != len(lines):
        raise ValueError('Incomplete log batch')
    if data.get('reset'):
        STATE['buffer_gaps'] += 1
        event('log_buffer_overrun', previous=old, oldest=data.get('oldest'), latest=latest)
    if latest > old and not reset and latest - old > len(lines) and not data.get('reset'):
        STATE['buffer_gaps'] += 1
        event('log_batch_gap', previous=old, latest=latest, returned=len(lines))
    if lines:
        # The batch ends at id `latest`, so the first returned line has id latest - count + 1.
        first = latest - len(lines) + 1
        append('runtime', [{'received_utc': stamp(), 'id': first + i, 'line': line} for i, line in enumerate(lines)])
        STATE['lines_archived'] += len(lines)
    STATE['cursor'] = latest
    STATE['last_success_utc'] = stamp()
    STATE['last_success_epoch'] = time.time()
    STATE['last_error'] = None
    if STATE.get('unreachable_since'):
        event('bridge_reachable_again', unreachable_since=STATE.pop('unreachable_since'))
    if time.time() - STATE.get('last_telemetry_epoch', 0) > 60:
        telemetry = get('/device.json')
        bridge = get('/bridge.json')
        try:
            bridge['safecastSampling'] = get('/diagnostics/safecast.json')
        except Exception as exc:
            bridge['safecastSampling'] = {'unavailable': type(exc).__name__}
        append('telemetry', [{'received_utc': stamp(), 'device': telemetry, 'bridge': bridge}])
        STATE['last_telemetry_epoch'] = time.time()
        STATE['device_id'] = telemetry.get('deviceId')
        STATE['measurement_age_ms'] = telemetry.get('measurementAgeMs')
        # The bridge firmware version is part of /bridge.json, not of the detector's /device.json.
        STATE['bridge_firmware'] = bridge.get('bridgeFirmware')
    if time.time() - STATE.get('last_crash_check_epoch', 0) > 10:
        try:
            crash = get('/diagnostics/crash.json')
            if crash.get('available'):
                # The record identity excludes bootId, so the same panic seen after later reboots is stored once.
                identity = {k: crash.get(k) for k in ('sequence', 'captureBootId', 'elfSha256', 'text')}
                digest = hashlib.sha256(json.dumps(identity, sort_keys=True).encode()).hexdigest()
                target = ROOT / ('crash-' + digest + '.json')
                if not target.exists():
                    tmp = target.with_suffix('.tmp')
                    tmp.write_text(json.dumps({'archived_utc': stamp(), 'record': crash}, indent=2))
                    os.replace(tmp, target)
                    STATE['crashes_archived'] += 1
                    event('panic_record_archived', file=target.name)
            previousBoot = STATE.get('device_boot_id')
            currentBoot = crash.get('bootId')
            if previousBoot is not None and currentBoot is not None and previousBoot != currentBoot:
                event('bridge_boot_id_changed', previous=previousBoot, current=currentBoot)
                STATE['boot_observations'] = STATE.get('boot_observations', 0) + 1
            STATE['device_boot_id'] = currentBoot
            STATE['panic_endpoint_available'] = True
        except urllib.error.HTTPError as e:
            if e.code == 404:
                STATE['panic_endpoint_available'] = False
            else:
                raise
        STATE['last_crash_check_epoch'] = time.time()


def loop():
    """Poll the bridge every INTERVAL seconds until STOP is set.

    Each cycle runs poll() under LOCK, records outages (the first failure after a success sets
    ``unreachable_since`` and increments ``outages``), updates the 48-hour soak window counters
    relative to an optional ``soak_baseline``, persists STATE, and writes ``soak-summary.json``
    once when the window has elapsed. The wait between cycles subtracts the cycle duration
    (monotonic clock) and is at least 0.1 s. On exit, STATE is persisted with ``running`` false.

    Returns:
        None.
    """
    event('collector_started', host=HOST, interval_seconds=INTERVAL)
    while not STOP.is_set():
        t = time.monotonic()
        with LOCK:
            try:
                poll()
            except Exception as exc:
                STATE['last_error'] = type(exc).__name__ + ': ' + str(exc)
                if not STATE.get('unreachable_since'):
                    STATE['unreachable_since'] = stamp()
                    STATE['outages'] += 1
                    event('bridge_unreachable', error=STATE['last_error'])
            STATE['soak_deadline_epoch'] = STATE['start_epoch'] + STATE['soak_duration_seconds']
            STATE['soak_deadline_utc'] = datetime.datetime.fromtimestamp(STATE['soak_deadline_epoch'], datetime.timezone.utc).isoformat()
            baseline = STATE.get('soak_baseline', {})
            STATE['soak_counters'] = {
                key: STATE.get(key, 0) - baseline.get(key, 0)
                for key in ('lines_archived', 'outages', 'crashes_archived', 'buffer_gaps', 'boot_observations')
            }
            STATE['soak_complete'] = time.time() >= STATE['soak_deadline_epoch']
            persist()
            if STATE['soak_complete'] and not (ROOT / 'soak-summary.json').exists():
                summary = {
                    **STATE,
                    'note': '48-hour wall-clock observation window; outages/buffer gaps are included. '
                    'Capture continues with bounded retention.',
                }
                (ROOT / 'soak-summary.json').write_text(json.dumps(summary, indent=2))
                event('soak_window_complete')
        STOP.wait(max(0.1, INTERVAL - (time.monotonic() - t)))
    with LOCK:
        STATE['running'] = False
        persist()
        event('collector_stopped')


class Handler(http.server.BaseHTTPRequestHandler):
    """Serves the archive index, a health check and the archived ``.json``/``.jsonl`` files."""

    def do_GET(self):
        """Handle a GET request.

        Routes: ``/`` and ``/index.html`` render an HTML page with the current STATE and links to
        every archive file; ``/health`` answers ``ok`` (Home Assistant watchdog); ``/files/<name>``
        streams one archive file in 64 KiB blocks. File names with path components or other
        suffixes are refused with 404, so only files directly in ROOT can be read.

        Returns:
            None.
        """
        name = self.path.split('?', 1)[0]
        if name in ('/', '/index.html'):
            files = sorted([f.name for f in ROOT.iterdir() if f.is_file() and f.suffix in ('.json', '.jsonl')], reverse=True)
            with LOCK:
                s = dict(STATE)
            b = (
                '<!doctype html><meta charset="utf-8"><title>RadPro logs</title><h1>RadPro log archive</h1>'
                '<p>Stored on Home Assistant; capture continues without a laptop.</p><pre>'
                + html.escape(json.dumps(s, indent=2))
                + '</pre><h2>Files</h2><ul>'
                + ''.join('<li><a href="files/' + html.escape(n) + '">' + html.escape(n) + '</a></li>' for n in files)
                + '</ul>'
            ).encode()
            self.send_response(200)
            self.send_header('Content-Type', 'text/html; charset=utf-8')
            self.send_header('Content-Length', str(len(b)))
            self.end_headers()
            self.wfile.write(b)
            return
        if name == '/health':
            self.send_response(200)
            self.end_headers()
            self.wfile.write(b'ok')
            return
        if name.startswith('/files/'):
            filename = name[len('/files/'):]
            f = ROOT / filename
            if pathlib.Path(filename).name == filename and f.is_file() and f.suffix in ('.json', '.jsonl'):
                self.send_response(200)
                self.send_header('Content-Type', 'text/plain; charset=utf-8')
                self.send_header('Content-Length', str(f.stat().st_size))
                self.end_headers()
                with f.open('rb') as source:
                    while data := source.read(65536):
                        self.wfile.write(data)
                return
        self.send_error(404)

    def log_message(self, *args):
        """Suppress the default per-request access log on stderr.

        Args:
            *args: Format string and values passed by BaseHTTPRequestHandler (ignored).

        Returns:
            None.
        """
        pass


if __name__ == '__main__':
    signal.signal(signal.SIGTERM, lambda *a: STOP.set())
    signal.signal(signal.SIGINT, lambda *a: STOP.set())
    server = http.server.ThreadingHTTPServer(('0.0.0.0', 8099), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()
    loop()
    server.shutdown()
