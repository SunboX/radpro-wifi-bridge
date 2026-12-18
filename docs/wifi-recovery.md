# Wi-Fi recovery and network waits

The bridge uses one reconnect state machine. It gives association and DHCP up to
10 seconds per attempt, preserves its retry delay across repeated disconnect
callbacks, and retries saved credentials while the recovery portal is active.
The local gateway is probed every 30 seconds after it has answered at least once.
Three failed probes force a reconnect even if the Wi-Fi driver still reports a
connection. A router that never answers ICMP does not arm this monitor.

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
