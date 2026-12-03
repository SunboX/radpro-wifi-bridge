# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline test for collector.py: replaces its HTTP client with fixtures and runs poll() cycles.

Covers the durable log cursor, log counter reset after a reboot, ring buffer overrun, panic
record archiving and deduplication of the same panic across reboots. Run directly with
``python3 tools/home_assistant_log_archive/test_collector.py``.
"""
import importlib.util
import json
import os
import pathlib
import tempfile
import urllib.error

path = pathlib.Path(__file__).parent / 'collector.py'


def main():
    """Load collector.py against a temporary archive directory and assert its poll() results.

    Sets ``RADPRO_LOG_DIR`` before import because the collector creates its archive at import
    time. Raises AssertionError on the first failed check.

    Returns:
        None.
    """
    with tempfile.TemporaryDirectory() as temp:
        os.environ['RADPRO_LOG_DIR'] = temp
        spec = importlib.util.spec_from_file_location('collector', path)
        c = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(c)
        responses = []
        crash = {'available': False, 'bootId': 1}

        def get(route):
            """Fixture replacement for collector.get().

            Args:
                route: Request path the collector asked for.

            Returns:
                The next queued /logs.json reply, or a fixed fixture for the other endpoints.

            Raises:
                AssertionError: For routes the collector is not expected to request.
            """
            if route.startswith('/logs.json'):
                return responses.pop(0)
            if route == '/device.json':
                return {'deviceId': 'fixture', 'measurementAgeMs': 0}
            if route == '/bridge.json':
                return {'heapFree': 100, 'bridgeFirmware': '1.2.3-fixture'}
            if route == '/diagnostics/safecast.json':
                return {'samples': 0, 'collecting': False, 'elfSha256': 'fixture'}
            if route == '/diagnostics/crash.json':
                return crash
            raise AssertionError(route)

        c.get = get

        # Initial batch, then an incremental batch.
        responses.append({'latest': 3, 'oldest': 1, 'lines': ['a', 'b', 'c'], 'returnedCount': 3, 'reset': False})
        c.poll()
        assert c.STATE['cursor'] == 3 and c.STATE['lines_archived'] == 3
        # The bridge firmware version comes from /bridge.json.
        assert c.STATE['bridge_firmware'] == '1.2.3-fixture'
        responses.append({'latest': 4, 'oldest': 1, 'lines': ['d'], 'returnedCount': 1, 'reset': False})
        c.poll()
        assert c.STATE['lines_archived'] == 4

        # The bridge rebooted: latest dropped below the cursor, so the full buffer is fetched again.
        responses.extend(
            [
                {'latest': 2, 'oldest': 1, 'lines': [], 'returnedCount': 0, 'reset': False},
                {'latest': 2, 'oldest': 1, 'lines': ['boot', 'reading'], 'returnedCount': 2, 'reset': False},
            ]
        )
        c.poll()
        assert c.STATE['cursor'] == 2 and c.STATE['lines_archived'] == 6

        # Ring buffer overrun reported by the bridge.
        responses.append({'latest': 1000, 'oldest': 998, 'lines': ['x', 'y', 'z'], 'returnedCount': 3, 'reset': True})
        c.poll()
        assert c.STATE['buffer_gaps'] == 1

        # A panic record is archived once ...
        crash = {'available': True, 'bootId': 2, 'captureBootId': 1, 'sequence': 1, 'elfSha256': 'fixture', 'text': 'FAKE PANIC FIXTURE'}
        c.STATE['last_crash_check_epoch'] = 0
        responses.append({'latest': 1000, 'lines': []})
        c.poll()
        assert c.STATE['crashes_archived'] == 1

        # ... and not again after a further reboot that still reports the same record.
        crash['bootId'] = 3
        c.STATE['last_crash_check_epoch'] = 0
        responses.append({'latest': 1000, 'lines': []})
        c.poll()
        assert c.STATE['crashes_archived'] == 1

        telemetry = [json.loads(line) for f in pathlib.Path(temp).glob('telemetry-*.jsonl') for line in f.read_text().splitlines()]
        assert telemetry[0]['bridge']['safecastSampling']['samples'] == 0

        c.persist()
        saved = json.loads((pathlib.Path(temp) / 'status.json').read_text())
        assert saved['cursor'] == 1000
        assert saved['device_boot_id'] == 3
        print('PASS: durable cursor, reboot detection, ring overrun, panic archiving and cross-reboot deduplication')


if __name__ == '__main__':
    main()
