# Wi-Fi recovery and network waits

The bridge uses one reconnect state machine. It gives association and DHCP up to
10 seconds per attempt, preserves its retry delay across repeated disconnect
callbacks, and retries saved credentials while the recovery portal is active.
The local gateway is probed every 30 seconds after it has answered at least once.
Three failed probes force a reconnect even if the Wi-Fi driver still reports a
connection. A router that never answers ICMP does not arm this monitor.

The state machine asks the Wi-Fi driver whether the station is online: it must be
associated (`esp_wifi_sta_get_ap_info()`) and hold an IPv4 address. It does not
use `WiFi.status()`. Arduino-ESP32 3.3.12 leaves that status at `WL_CONNECTED`
when an access point ends an established connection with
`WIFI_REASON_AUTH_EXPIRE` (2), until the IP-lost timer fires 120 seconds later.
A bridge that trusted it treated its pending reconnect as complete and stayed
offline until the next power cycle. Nothing else reconnects the station, because
ESP-IDF never does and the bridge disables the Arduino auto-reconnect. An
offline station therefore always has a reconnect scheduled, except during
onboarding without stored credentials.

Outbound publishers must not prevent recovery from running. The cooperative
response-wait callback services the Wi-Fi recovery state machine, the web portal,
and the existing MQTT connection. It does not recursively publish another batch.
OpenSenseMap TCP and socket waits are limited to 3 seconds and its TLS handshake
to 5 seconds. Publishers close completed responses instead of waiting indefinitely
for the remote server to close a connection whose remaining body is unused.

The web portal stops while the station is offline and starts again once it is back.
WiFiManager deletes its web server on stop and creates a new one on start. The web
server of Arduino-ESP32 3.3.12 (and 2.0.17) did not free the arguments of its last
request on deletion, so every outage cost about 200 bytes of heap, more after a form
was submitted. `cmake/arduino_webserver.cmake` frees them.

USB response callbacks queue MQTT values for the main loop. Repeated values of
the same command type replace the pending value, keeping the backlog bounded
while a network request is in progress. Only the main loop writes MQTT packets,
so telemetry cannot interrupt a streamed discovery packet.

These changes address network waits and reconnect servicing. They do not establish
a fix for the separate SYSTIMER/interrupt-watchdog stalls reported in issue #21.
A short successful reconnect test cannot rule out a failure that previously took
days to appear. Diagnose such a failure with a continuous serial log including
the reset reason and panic backtrace.

## Outage history

`/bridge.json` includes a `wifiOutages` object. It keeps the latest four station
outages in NVS (namespace `bridge-wifi`), so the record of an outage survives
the restart or power cycle that often ends it. An outage starts with the first
disconnect event and ends when the station gets an IP address again.

| Field | Meaning |
| ----- | ------- |
| `ongoing` | `true` while the station is offline in the current boot. |
| `storageErrors` | Failed NVS writes of the history since boot. |
| `outages[].outcome` | `ongoing`, `recovered`, or `interrupted by restart` (the bridge restarted before the station recovered). |
| `outages[].bootId`, `currentBoot` | Boot that recorded the outage, and whether it is the running boot. |
| `outages[].startedEpoch` | Start in Unix seconds; missing when the clock was not set yet. |
| `outages[].durationMs` | Time offline (`recovered`), or time until the last save before the restart (`interrupted by restart`). |
| `outages[].offlineMs` | Time offline so far, only for an `ongoing` outage. |
| `outages[].firstReason` | ESP-IDF `wifi_err_reason_t` that started the outage. |
| `outages[].lastReason`, `lastFailureReason` | Latest reason, and the latest one that was not the bridge's own disconnect. |
| `outages[].disconnects` | Disconnect events, split into `localLeaves` (the bridge's own), `authFailures`, and `linkFailures`. |
| `outages[].reconnectAttempts` | Reconnect requests the bridge issued during the outage. |

Counters saturate at 65535. The bridge writes the history when an outage opens
or closes, and every five minutes while an outage is ongoing, so a restart can
lose up to five minutes of counts and of the recorded length. The serial and web
log print a summary when an outage ends, and at boot when the previous boot
ended during one. An outage with one disconnect and no reconnect attempts over
many minutes means the reconnect state machine stopped retrying.

Every reconnect attempt disconnects before it connects, which reports
`WIFI_REASON_ASSOC_LEAVE` (8), or `WIFI_REASON_STA_LEAVING` (36) while the
station is not associated. The bridge calls `esp_wifi_disconnect()` and
`esp_wifi_connect()` for this, because `WiFi.reconnect()` in Arduino-ESP32 3.x
skips the disconnect unless the station is associated. These own disconnects are
counted as `localLeaves` and do not raise LED code 3. Common link reasons are `200` (beacon timeout),
`201` (AP not found), and `203` (association failed). `15`, `202`, and `204`
point at a rejected passphrase. `2` and `205` also raise code 3, but they mean
that the access point did not answer the login; with a passphrase that worked
before, suspect the access point or a weak link rather than the credentials.

## DNS request safety

The resolver in Arduino-ESP32 3.3.12 (`NetworkManager::hostByName()`) calls
`lwip_getaddrinfo()` on the calling task. This is thread-safe, unlike the raw DNS
API that version 2.0.17 used, but it has two faults for the bridge. It blocks the
main loop until every DNS server and retry has been tried, so MQTT, USB and the
portal stand still. After a failed lookup it returns a non-zero error code, which
the framework's own callers take for success and then connect to `0.0.0.0`.

The bridge patches that entry point at build time (`cmake/arduino_dns.cmake`).
Hostname resolution uses the same thread-safe socket API on one persistent
worker, and a failure returns 0. Its fixed request buffer
stays owned by the worker until all DNS retries finish. A caller still waits at
most 15 seconds for its lookup; a late answer is discarded without touching the
caller. While an abandoned lookup is still running, another hostname lookup
fails safely as busy. Numeric IP addresses retain their direct fast path.

`/bridge.json` includes a `dns` object with readiness, pending state and counters
for lookups, successes, failures, caller timeouts, busy returns and late worker
completions. The Home Assistant archive captures these with its regular telemetry.
The patch does not explain every DNS panic or the original SYSTIMER watchdog report.
