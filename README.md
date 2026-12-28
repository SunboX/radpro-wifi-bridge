<img src="docs/pictures/radpro-icon.svg" width="112" height="112" alt="RadPro WiFi Bridge radiation trefoil icon" />

# RadPro WiFi Bridge (ESP32-S3)

[![AI-assisted PRs welcome](https://img.shields.io/badge/AI--assisted_PRs-welcome-brightgreen)](AI_POLICY.md)

![RadPro WiFi Bridge](docs/pictures/radpro_wifi_bridge_connected_to_fs-600.jpg)

Wi-Fi/USB bridge firmware for **Rad Pro class** Geiger counters, built on the excellent open-source Rad Pro firmware from https://github.com/Gissio/radpro.  
The ESP32-S3 enumerates the detector as a vendor-specific CDC device, provides status over the debug UART, keeps a heartbeat on the on-board WS2812, and mirrors telemetry to MQTT plus supported open-data services. Configuration is handled through a captive portal that stays available as a normal web UI once the device is on the network.

**Compatibility note:** Tested with **Bosean FS‑600**, **Bosean FS‑5000** (CH340) running firmware **“Rad Pro 3.1.1”**, **FNIRSI GC‑01** running firmware **“Rad Pro 3.0.1”** and **“Rad Pro 3.1test17”**, and **FNIRSI GC‑03** running firmware **“Rad Pro 3.1test17”**. Recent GC‑01 units that enumerate as standard STM32 CDC devices are supported as well. If you encounter problems with other adapters, please open an issue so we can track it. I’m happy to help, but I can’t afford to buy every device — get in touch if you’re able to loan or sponsor hardware for debugging.

**Tested Geiger counters**

-   FNIRSI GC-01
-   FNIRSI GC-03
-   Bosean FS-600
-   Bosean FS-5000 (tested by @wern0r)

**Not yet tested**

-   FS2011
-   YT-203B
-   Bosean FS-1000
-   JOY-IT JT-RAD01
-   GQ GMC-800

---

## Highlights

-   **TinyUSB host stack** with a CH34x VCP shim so the RadPro enumerates reliably on the ESP32-S3 OTG port.
-   **DeviceManager command queue** that boots the tube, logs identity/metadata, and keeps issuing telemetry `GET` commands.
-   **Wi-Fi configuration portal** (WiFiManager based) that launches an AP when credentials fail, serves the same form at `http://<device-ip>/`, and persists settings to NVS. A one-click “Restart Device” action is exposed in the UI.
-   **Runtime Wi-Fi diagnostics & startup control**: countdown-driven boot with serial overrides, plus SSID/IP/RSSI logging after the main firmware starts.
-   **MQTT publisher** with templated topics. Every successful RadPro response is forwarded at the configured `readIntervalMs`; publish success/failure drives LED pulses and console messages.
-   **Cloud publishers** for MQTT, OpenSenseMap, OpenRadiation, GMCMap, and Radmon.org with per-service toggles in the web portal.
-   **Home Assistant discovery** payloads so MQTT entities appear automatically once the bridge is online.
-   **Prometheus metrics** at `/metrics` for radiation and battery readings, with device information labels. See [docs/prometheus.md](docs/prometheus.md) for scrape configuration and metric details.
-   **OTA bridge firmware updates** via the web portal (or browser-based ESP Web Tools installer) so you can stay current without reflashing over USB.
-   **Experimental detector firmware updates** to Rad Pro 3.2 for compatible Bosean and GQ models. The portal shows the latest Rad Pro release from GitHub and can download the matching image in the browser; manual uploads still work. Every image is checked against a compiled SHA-256 catalog and verified by readback. See [supported devices, data flow and manual testing](docs/radpro-detector-update.md).
-   **RGB LED state machine** (WS2812 on GPIO 48) that communicates boot, Wi-Fi, USB, and error states without needing the serial console.

---

## Hardware Assembly

Need help soldering the ESP32-S3 jumpers or printing the enclosure? Follow the step-by-step guide in [docs/assembly.md](docs/assembly.md). If you are sourcing your own board, see [docs/board-requirements.md](docs/board-requirements.md) for the recommended model and the minimum requirements for the default build.

---

## Board Requirements

The default setup now targets **ESP32-S3-DevKitC-1-N16R8**. The discontinued
**ESP32-S3-DevKitC-1-N16R8V** remains compatible, but it is no longer treated as
the only valid choice.

- **Recommended board:** `ESP32-S3-DevKitC-1-N16R8` (16 MB flash, 8 MB PSRAM, two USB ports, onboard WS2812).
- **Default build requirement:** `16 MB` flash, because the repository ships a dual-OTA layout plus a `2 MB` LittleFS partition.
- **Current firmware requirement:** PSRAM is optional for the current source tree; the default firmware builds without enabling PSRAM-specific support.

See [docs/board-requirements.md](docs/board-requirements.md) if you want to compare alternative boards or port the firmware to a smaller flash layout.

---

## Web Installer (ESP Web Tools)

Flash the bridge firmware straight from your browser: https://SunboX.github.io/radpro-wifi-bridge/web-install/ (v2.0.0)

Connect the ESP32-S3 via USB, click **Install**, and follow the prompts—no local toolchain required. OTA updates of the bridge firmware are also available from the web portal once a network connection is active.

---

## PlatformIO Install

1. Install [PlatformIO](https://platformio.org/) and open this project.
2. The default environment targets the project-local **ESP32-S3 DevKitC-1 (N16R8)** profile with TinyUSB host support (`platformio.ini`) and a custom `partitions.csv` that provides two OTA slots plus a `2 MB` LittleFS partition on `16 MB` flash.
3. Connect the board with **two** USB cables:
    - CP210x (UART) port → logs & commands (`Serial0`, 115200 baud).
    - Native USB-OTG port → leave free for the RadPro sensor.
4. Flash with `platformio run --target upload` (or `--target upload --target monitor` to auto-open the serial monitor).

The firmware uses PlatformIO's `platformio/espressif32` 8.0.0 with Arduino-ESP32 3.3.12
on ESP-IDF 5.5.5. Four build-local patches in `cmake/` correct or extend that pinned
framework. Each one writes a changed copy to `framework-patches/` inside the build
directory, leaves the installed framework alone, and stops the build when the original
source is not the reviewed version. Review all four when upgrading the platform.

- `cmake/arduino_dns.cmake` replaces `NetworkManager::hostByName()`. The original blocks
  the main loop until every DNS server and retry has been tried, and returns a non-zero
  error code that its callers take for success. See
  [docs/wifi-recovery.md](docs/wifi-recovery.md#dns-request-safety).
- `cmake/arduino_webserver.cmake` frees the argument arrays of the last request when a
  `WebServer` is destroyed. The original keeps them, and WiFiManager recreates its web
  server after every Wi-Fi outage, so each outage cost about 200 bytes of heap.
- `cmake/esp_idf_usb_hub.cmake` keeps the USB hub state alive until its root-port
  interrupt is disabled during host teardown.
- `cmake/esp_idf_panic_capture.cmake` copies the panic output to the crash recorder
  (`/diagnostics/crash.json`).

Two patches that Arduino-ESP32 2.0.17 needed are gone, because version 3.3.12 contains
the fixes: a leftover `errno` no longer disconnects a healthy socket, and the web server
limits request headers itself. `WEBSERVER_MAX_HEADER_WAIT` in `platformio.ini` sets that
limit to three seconds for the request line and all headers together; a single line may
have up to 4096 bytes. Host tests check both against the installed framework.

PlatformIO compiles the Network and WebServer libraries a second time, outside the
ESP-IDF build. `tools/arduino_framework_patches.py` substitutes the patched copies there as
well and stops the build if one is missing.

`tools/wifimanager_warnings.py` compiles WiFiManager 2.0.17 with format mismatches as
warnings, because ESP-IDF 5 otherwise treats them as errors. The bridge's own code keeps
the strict setting.

`pio run` on its own builds only the LittleFS image. Use `pio run --target buildprog` for
the firmware and `pio run --target buildfs` for the image. `--target upload` builds and
flashes both.

Run the host regression tests with `python3 tools/run_host_tests.py` after installing
the PlatformIO dependencies. The framework tests run the installed core methods, for
patched ones before and after patching, and check that changed sources are rejected.
On macOS, pass `--sdk <path-to-MacOSX.sdk>` if the compiler needs an explicit SDK.

---

## First Boot & Portal

1. Watch the countdown on the UART. Enter `start` to skip the delay or adjust it with `delay <ms>`.
2. On first boot— or whenever stored credentials fail— the firmware hosts a captive portal named `<device name> Setup`. After Wi-Fi joins successfully the same configuration UI is served at `http://<device-ip>/`.

---

## Wi-Fi Configuration Portal

`WiFiPortalService` keeps the setup UI reachable whether the bridge is broadcasting a captive portal (`<deviceName> Setup`) or already joined to your LAN (`http://<device-ip>/`). Use it to edit Wi-Fi credentials, toggle MQTT/OpenSenseMap/OpenRadiation/Safecast/GMCMap/Radmon publishers, or trigger a remote restart (menu button, `POST /restart` with the portal's CSRF token; other methods get `405`). All changes are persisted to NVS immediately and the console logs SSID/IP/RSSI updates for quick troubleshooting.

![Wi-Fi portal Main Menu](docs/pictures/radpro_wifi_bridge_screens/Main_Menu.png)

![Wi-Fi setup form](docs/pictures/radpro_wifi_bridge_screens/WiFi_Setup.png)

---

## MQTT Publishing

Need a step-by-step walkthrough? See [docs/mqtt-home-assistant.md](docs/mqtt-home-assistant.md) for detailed MQTT broker setup and Home Assistant discovery notes.

The `MqttPublisher` mirrors every RadPro response to MQTT once you enable it in the portal. Topics are templated (`stat/radpro/<deviceid>/<leaf>` by default), retained, and paired with Home Assistant discovery payloads so entities appear automatically. Successful publishes pulse the LED green while the bridge is not in error mode; routine broker outages stay in the console so the bridge can keep showing its healthy USB/Wi-Fi state on the LED. Authentication, configuration, or telemetry alarm states still keep priority on the LED.

---

## OpenSenseMap Publishing

For screenshots and a full walkthrough see [docs/opensensemap.md](docs/opensensemap.md).

Toggle the feature on via **Configure OpenSenseMap**, paste in your box/token/sensor IDs, and the bridge will bundle tube rate + dose rate readings into HTTPS posts every few seconds. Nothing is transmitted while the toggle is off or IDs are blank.

---

## OpenRadiation Publishing

For the setup flow and field-by-field notes see [docs/openradiation.md](docs/openradiation.md).

Enable **Configure OpenRadiation**, enter your API key plus OpenRadiation user ID/password, and fill in the station location metadata used by the OpenRadiation API. The bridge can reuse the connected detector's device ID automatically when the optional apparatus ID is left blank, and the page exposes direct links to the public OpenRadiation map, a redacted dry-run payload preview, and the latest successfully published measurement.

---

## Safecast Publishing

For the full Safecast setup flow and troubleshooting notes see [docs/safecast.md](docs/safecast.md).

Enable **Safecast konfigurieren**, enter your Safecast API key and station coordinates, choose `cpm` or `µSv/h`, and set the upload interval. The bridge posts averaged direct measurements to Safecast, supports one-shot test uploads from the portal, masks the saved API key in the UI, and includes a checkbox plus custom endpoint override for running against a test system instead of production.

---

## GMCMap Publishing

Need screenshots and credentials pointers? See [docs/gmcmap.md](docs/gmcmap.md).

Enable GMCMap support, enter your Account ID/Device ID, and the bridge posts CPM + µSv/h pairs to `log2.asp` roughly once per minute. Leave it disabled if you don’t use GMCMap—no traffic is generated unless credentials are populated.

---

## Radmon Publishing

For screenshots and the full walk-through see [docs/radmon.md](docs/radmon.md).

Enable the Radmon toggle, enter your station username plus data-sending password, and the bridge submits CPM (and µSv/h when available) once per minute. Disable the feature if you don’t use radmon.org; no HTTP requests are made until valid credentials exist.

---

## Persistent diagnostic logs

See [the Home Assistant log archive](tools/home_assistant_log_archive/README.md)
for capture without a connected laptop, reboot-persistent panic records, and
on-device snapshots of stalled polling and USB traffic in `/bridge.json`.

## USB Recovery

The bridge restarts automatically if a previously responding detector stops
replying for five minutes and USB host recovery does not restore communication.
Use **USB Recovery** in the web interface to disable this watchdog or change the
timeout. It stays inactive until the first detector response and during firmware
updates. See [docs/usb-recovery.md](docs/usb-recovery.md) for details.
If the application itself missed the entire polling window while USB stayed
connected, the watchdog gives the detector one fresh poll and up to 15 seconds
to reply.

USB host restarts stop workers cooperatively, drain canceled transfers before
releasing interfaces, and uninstall the host on the core that installed it.
Disconnect callbacks defer device cleanup to the worker so USB event processing
can finish; a cleanup timeout keeps the resources intact for a later retry.

---

## LED Feedback

Base modes communicate long-running state (default brightness is gentle to avoid glare):

| Mode              | Pattern / Colour              | Meaning                                                        |
| ----------------- | ----------------------------- | -------------------------------------------------------------- |
| `Booting`         | Magenta blink (~0.4 s period) | Firmware initialising before the countdown runs.               |
| `WaitingForStart` | Yellow blink (~0.6 s period)  | Startup delay active; awaiting timeout or `start` command.     |
| `WifiConnecting`  | Blue blink (~0.6 s period)    | Attempting to join the configured WLAN.                        |
| `WifiConnected`   | Cyan steady                   | Wi-Fi joined; USB device not yet ready.                        |
| `DeviceReady`     | Bright green steady           | RadPro enumerated and telemetry queue active.                  |
| `Error`           | Amber blink (~0.5 s period)   | Device communication or telemetry activity failed; check the console for the current alarm. |

Event pulses temporarily override healthy base colours. Error mode and latched fault patterns keep priority so alarms are not masked:

-   **MQTT success:** bright green flash (~150 ms).
-   **Device command error:** bright red flash (~250 ms) and a console log (`Device command failed: <id>`).
-   **Routine MQTT disconnects:** logged to the console, but they no longer force the LED into the red/amber fault pattern while Wi‑Fi + USB + detector are otherwise healthy.

### Fault Blink Codes

Certain faults latch a repeating red/orange sequence so you can diagnose issues without watching the serial log. The pattern always starts with **one red blink**, followed by the number of **orange blinks** listed below; the sequence then pauses briefly and repeats.

| Code | Issue                                            | LED pattern         |
| ---- | ------------------------------------------------ | ------------------- |
| 1    | NVS load failed (preferences missing)            | red ×1 → orange ×1  |
| 2    | NVS write failed (configuration not saved)       | red ×1 → orange ×2  |
| 3    | Wi‑Fi login rejected or not answered by the AP   | red ×1 → orange ×3  |
| 4    | Wi‑Fi link lost, AP not found, or no IP (DHCP)   | red ×1 → orange ×4  |
| 5    | Captive/config portal still required             | red ×1 → orange ×5  |
| 6    | MQTT broker unreachable / DNS failure            | red ×1 → orange ×6  |
| 7    | MQTT authentication failure                      | red ×1 → orange ×7  |
| 8    | MQTT connection reset while publishing           | red ×1 → orange ×8  |
| 9    | MQTT discovery payload exceeded buffer           | red ×1 → orange ×9  |
| 10   | USB device disconnected / CDC error              | red ×1 → orange ×10 |
| 11   | USB interface descriptor parse failure           | red ×1 → orange ×11 |
| 12   | TinyUSB handshake unsupported                    | red ×1 → orange ×12 |
| 13   | `GET deviceId` timed out                         | red ×1 → orange ×13 |
| 14   | Command queue timeout / retries exhausted        | red ×1 → orange ×14 |
| 15   | Tube sensitivity missing (dose rate unavailable) | red ×1 → orange ×15 |
| 16   | Wi‑Fi reconnect after config save still failing  | red ×1 → orange ×16 |
| 17   | Captive portal resource exhaustion               | red ×1 → orange ×17 |
| 18   | LED controller stuck in Wi‑Fi mode               | red ×1 → orange ×18 |
| 19   | Application image larger than partition          | red ×1 → orange ×19 |
| 20   | Upload attempted on wrong serial port            | red ×1 → orange ×20 |
| 21   | Home Assistant using stale discovery state       | red ×1 → orange ×21 |
| 22   | Home Assistant broker without retained discovery | red ×1 → orange ×22 |
| 23   | Last reset caused by brownout                    | red ×1 → orange ×23 |
| 24   | Last reset caused by watchdog                    | red ×1 → orange ×24 |

Code 3 is raised only for disconnect reasons that report a login the access point rejected or did not answer, or a failed key handshake. The bridge's own disconnect before each reconnect attempt (`WIFI_REASON_ASSOC_LEAVE`) raises no code; lost beacons, a missing AP, and refused associations show code 4. See [docs/wifi-recovery.md](docs/wifi-recovery.md#outage-history) for the outage history in `/bridge.json`.

The lowest-numbered active fault is displayed. Resolving the root cause (for example, restoring Wi‑Fi credentials or saving NVS successfully) clears that code and reveals any higher-numbered faults that remain. Some codes are reserved for diagnostic scenarios outside normal runtime, but the blink language stays consistent if you raise them manually.

---

## Serial Console Commands (`Serial0`)

| Command      | Description                                                   |
| ------------ | ------------------------------------------------------------- |
| `start`      | Skip the remaining startup delay and begin immediately.       |
| `delay <ms>` | Set a new startup delay (milliseconds) and restart the timer. |
| `raw on/off` | Enable or disable raw USB frame logging.                      |
| `raw toggle` | Toggle raw USB logging.                                       |

While waiting for the boot delay the console prints `Starting in …` once per second. After the bridge starts, only device data, Wi-Fi status changes, and MQTT diagnostics are logged— the old “Main loop is running.” chatter is gone.

Raw USB logging is invaluable when reverse-engineering RadPro responses; disable it once finished to minimise serial traffic.

Application debug messages carry the same timestamp in the serial console and
web debug console: `[HH:MM:SS.mmm UTC]` once the clock is synchronized. Before
that, `[up HH:MM:SS.mmm]` shows elapsed time since boot. A timestamp is captured
when a line starts, so separate `print()` calls share one timestamp. Existing
entries keep their original timestamps when the web console is opened later.
ESP-IDF and bootloader messages retain their own logging format.

---

## Device Telemetry Flow

1. **USB enumeration** uses TinyUSB with a CH34x fallback so the RadPro reliably appears as a CDC device. The bridge starts an open attempt only after the USB host has finished enumerating a device. A device that a vendor driver claims (CH340/CH341/CH9102) is opened only through that driver, never through the generic CDC-ACM path, which would leave the UART baud rate unset. Before each attempt the bridge reads the VID/PID from the enumerated device, so an "any device" attempt recognizes a claimed device too. When the vendor driver fails, the console shows its error once per device (`USB diag: vendor VCP open failed ... (<error>)`).
2. **Handshake:** `GET deviceId` logs the raw ID, model, firmware, and locale. Additional metadata (`devicePower`, `deviceBatteryVoltage`, `deviceTime`, `tube` parameters) is fetched immediately afterwards.
3. **Continuous polling:** `GET devicePower`, `GET tubePulseCount`, and `GET tubeRate` are queued at the configured interval (`readIntervalMs`, clamped to ≥ 500 ms).
4. **Activity guard:** `devicePower=0`, repeated telemetry timeouts after live data was seen, or a tube pulse counter that stops advancing raises an amber telemetry alarm, clears pending measurement uploads, and suppresses stale tube readings until the detector reports live data again.
5. **MQTT forwarding:** each healthy successful response is offered to the MQTT publisher; failures propagate to the LED and console.
6. **Optional diagnostics:** enable raw USB logging for byte-level traces or request `randomData` / `dataLog` from higher-level code to stream ad-hoc payloads.

Retries, back-off, and duplicate suppression are handled inside `DeviceManager`.

---

## Project Structure

| Path                                                                                                    | Purpose                                                                                                                                            |
| ------------------------------------------------------------------------------------------------------- | -------------------------------------------------------------------------------------------------------------------------------------------------- |
| `src/main.cpp`                                                                                          | Arduino entry point: startup sequencing, Wi-Fi orchestration, LED updates, telemetry loop.                                                         |
| `src/BridgeDiagnostics.*`, `src/UsbRecoveryPolicy.h`                                                    | Bridge-level fault/LED diagnostics and the USB recovery decision policy.                                                                           |
| `components/usb_host_cdc_acm`, `components/usb_host_vcp`, `components/usb_host_ch34x_vcp`               | Vendored Espressif ESP-IDF USB host components (CDC ACM, virtual COM port, CH34x driver).                                                          |
| `lib/UsbCdcHost`                                                                                        | High-level USB CDC host wrapper used by `DeviceManager`, split into lifecycle, attach, I/O and firmware-session files.                             |
| `lib/DeviceManager`                                                                                     | Command queue, response parsing, retries/back-off, publish callbacks.                                                                              |
| `lib/AppSupport/AppConfig`, `ConfigPortal`                                                              | Persistent settings and the Wi-Fi configuration portal (HTTP handlers, OTA, detector update, USB recovery pages).                                  |
| `lib/AppSupport/Mqtt`                                                                                   | MQTT transport, Home Assistant discovery, topics, retained publishing.                                                                             |
| `lib/AppSupport/OpenSenseMap`, `OpenRadiation`, `Safecast`, `GmcMap`, `Radmon`, `Publishing`            | Service publishers, payload/protocol helpers, log redaction, shared HTTP response handling.                                                        |
| `lib/AppSupport/DeviceHealth`, `DeviceInfo`, `Led`, `Logging`, `Runtime`                                | USB recovery watchdog, device/bridge info pages and `/metrics`, LED patterns, debug and crash logs, stall diagnostics.                             |
| `lib/AppSupport/Network`, `Http`, `Time`, `FileSystem`, `Ota`, `RadProUpdate`                           | DNS resolver, HTTP header reader, time sync, LittleFS helpers, bridge OTA, guarded Rad Pro detector firmware updates.                              |
| `data/portal/`                                                                                          | Portal HTML, CSS, plain JavaScript and `locales/en.json` / `locales/de.json`, shipped in the LittleFS image.                                       |
| `cmake/`                                                                                                | Build-local patches for the pinned Arduino-ESP32 core and ESP-IDF (see [PlatformIO Install](#platformio-install)).                                 |
| `test/host/`                                                                                            | Host regression tests (C++17, Node.js, Python) with framework shims in `test/host/include/`; run with `python3 tools/run_host_tests.py`.           |
| `docs/assembly.md`                                                                                      | Hardware assembly guide (solder bridges, enclosure, flashing).                                                                                     |
| `docs/mqtt-home-assistant.md`                                                                           | Detailed MQTT/Home Assistant setup guide.                                                                                                          |
| `docs/opensensemap.md`, `docs/openradiation.md`, `docs/safecast.md`, `docs/gmcmap.md`, `docs/radmon.md` | Service-specific publishing guides and setup notes.                                                                                                |
| `docs/web-install/`                                                                                     | Browser-based installer (ESP Web Tools) plus staged firmware bundle (`firmware/latest`).                                                           |
| `tools/`                                                                                                | PlatformIO build hooks (`arduino_framework_patches.py`, `copy_firmware.py`, `create_ota_zip.py`, `auto_uploadfs.py`), the host test runner, the Rad Pro image catalog generator (`update_radpro_catalog.py`) and the Home Assistant log archive app. |
| `platformio.ini`                                                                                        | PlatformIO configuration targeting the ESP32-S3 DevKitC-1 with TinyUSB host support.                                                               |
| `AGENTS.md`                                                                                             | Coding, testing and release rules for contributors and AI coding agents.                                                                           |

---

## Roadmap

-   Add configurable reporting thresholds / batching beyond the global interval.
-   Validate the experimental Rad Pro detector firmware update on real hardware for each supported model (see [docs/radpro-detector-update.md](docs/radpro-detector-update.md)).
-   Investigate additional publisher targets:
    -   **uRADMonitor** – global network with proprietary + DIY kits; includes API protocols for feeding third-party data once a device is registered.
    -   **GammaSense** – Waag/RIVM citizen sensing initiative; API access may require project partnership depending on phase/status.

---

## License

This project is available under two licensing options:

### 1. Open-source license

GNU General Public License v3.0 or later (`GPL-3.0-or-later`).

You may use, modify, and distribute this project under the GPL. If you distribute modified versions or larger works based on this project, they must comply with the GPL, including source-code availability requirements.

Documentation, tutorials, diagrams, screenshots, and non-code media are licensed under Creative Commons Attribution-ShareAlike 4.0 (`CC-BY-SA-4.0`) unless otherwise marked.

Case and hardware design files are licensed under the CERN Open Hardware Licence Version 2 - Strongly Reciprocal (`CERN-OHL-S-2.0`) unless otherwise marked.

### 2. Commercial/proprietary license

For use in closed-source, proprietary, or otherwise GPL-incompatible products, a separate commercial license is required.

Commercial licensing contact: **mail@andrefiedler.de**

### Attribution / notices

Copyright (C) 2026 André Fiedler.

Original source: https://github.com/SunboX/radpro-wifi-bridge

Copyright, license, attribution, and source-origin notices must be preserved as required by the GPL and the notice files in this repository.

Bundled third-party components keep their own licenses. See the license files and SPDX metadata within `components/` and `data/portal/js/jszip.min.js` for those terms.
