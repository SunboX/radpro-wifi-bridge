# AGENTS

AI is welcome here, see [AI_POLICY.md](AI_POLICY.md).

## Project Overview

- Repository: `radpro-wifi-bridge`
- Purpose: ESP32-S3 firmware that connects a Rad Pro Geiger counter over USB (CDC ACM / CH34x) to Wi-Fi. It publishes readings to MQTT/Home Assistant, Prometheus (`/metrics`), OpenSenseMap, OpenRadiation, Safecast, GMCMap, and Radmon. It also serves a configuration portal, updates itself over the air, and runs guarded firmware updates for the connected Rad Pro detector.
- Firmware entry point and bridge-level policies are in `src/` (`main.cpp`, `app_main.cpp`, `BridgeDiagnostics.*`, `UsbRecoveryPolicy.h`).
- Application modules are in `lib/`: `lib/DeviceManager/` (command queue, reply parsing, retries), `lib/UsbCdcHost/` (USB CDC host wrapper and USB policies), and `lib/AppSupport/<Feature>/` (config, portal, publishers, logging, runtime, OTA, Rad Pro update).
- Vendored Espressif USB host components are in `components/` (Apache-2.0).
- Build-local patches for the pinned Arduino-ESP32 core and ESP-IDF are in `cmake/` and are included from the root `CMakeLists.txt`.
- Portal assets (HTML, CSS, plain JavaScript, `locales/en.json`, `locales/de.json`) are in `data/portal/` and ship in the LittleFS image.
- PlatformIO build hooks and helper scripts are in `tools/`. The Home Assistant log archive app is in `tools/home_assistant_log_archive/`.
- Host tests (C++17, Node.js, Python) are in `test/host/`, with Arduino, FreeRTOS, ESP-IDF, and library shims in `test/host/include/`.
- User documentation is in `README.md` and `docs/*.md`. The ESP Web Tools installer and published firmware bundles are in `docs/web-install/`.
- Design specs and implementation plans are in `docs/superpowers/specs/` and `docs/superpowers/plans/` with dated file names (`YYYY-MM-DD-<topic>[-design].md`). The directory is git-ignored. Keep new notes there local unless the user asks to commit them.

## Build, Run, Test

- If `pio` is not on `PATH`, use the PlatformIO Core binary at `~/.platformio/penv/bin/pio`.
- Install PlatformIO dependencies: `pio pkg install`
- Build the firmware and the LittleFS image: `pio run`
- Flash the bridge: `pio run --target upload`. `tools/auto_uploadfs.py` uploads the LittleFS image in the same run.
- Flash and open the serial console (CP210x UART, 115200 baud): `pio run --target upload --target monitor`
- Run all host tests: `python3 tools/run_host_tests.py`
- Run a subset while iterating: `python3 tools/run_host_tests.py --filter <name-fragment>`. On macOS, add `--sdk <path-to-MacOSX.sdk>` if the compiler needs an explicit SDK.
- Run the log archive tests: `python3 tools/home_assistant_log_archive/test_collector.py`
- Prefer repo scripts and PlatformIO targets over ad hoc commands when an equivalent exists.
- PlatformIO drives the ESP-IDF CMake build (`CMakeLists.txt`, `src/CMakeLists.txt`, `cmake/*.cmake`). Add build steps there or as hooks in `tools/` referenced from `platformio.ini`. Do not invent a parallel build path.
- A build rewrites tracked release artifacts: `docs/web-install/firmware/latest/*.bin` and `docs/web-install/firmware/firmware_<manifest version>.zip`. It also touches `tools/__pycache__/`. Commit these files only as part of a release.
- If you touch `src/`, `lib/`, `components/`, or `cmake/`, run the full host test suite and `pio run`.
- If you touch `data/portal/`, run the host tests (the portal tests are `test/host/*_test.js`) and `pio run` so the LittleFS image still builds and fits.
- Flash, reboot, or reconfigure a physical bridge or detector only when the user asks. Host tests run without hardware.

## Coding Style And Naming Conventions

- Follow the existing C++ style: 4-space indent, braces on their own line, namespace contents not indented, `#pragma once` in headers. Use `PascalCase` for types and file names, `camelCase` for functions and variables, `k` prefixes for named constants, and `g_` prefixes for file-scope state.
- Put the unit in the name of every time, size, or rate value, for example `kMinReadIntervalMs` or `kDefaultUsbRecoveryTimeoutSeconds`.
- Follow `.prettierrc.json` for portal JavaScript, HTML, CSS, and JSON: 4-space indent, single quotes, no semicolons, no trailing commas, `printWidth` 140.
- Keep `.cpp`, `.h`, `.js`, and `.py` files under 1000 lines when practical. Split by responsibility before a file becomes hard to navigate. A large class may span several `<Class><Area>.cpp` files, as `WiFiPortalService` does. Move unrelated code out of oversized files when a change touches them substantially.
- Use curly braces and multiline bodies for every `if` and `else` branch and every `for`, `while`, and `do…while` loop, including single-statement bodies. This applies to C++ and JavaScript. Keep `else if` chains and put each branch body on its own lines. Format `switch`, `try`, and `catch` blocks across multiple lines as well.
- Document every named function and method, including constructors, private helpers, and functions in anonymous namespaces. Use Doxygen-style comments (`/** ... */` with `@param` and `@return`) for C++, JSDoc for portal JavaScript, and docstrings for Python tools.
- Explain each function's responsibility and contract. Describe every parameter, including units, valid ranges, defaults, and whether a pointer may be null. Describe return values, including sentinel values and failure results.
- Document what callers need to know: blocking behavior and the maximum wait, which task or callback context may call the function, ownership and lifetime of pointers and buffers, input mutation, and side effects on persisted settings (Preferences/NVS, LittleFS).
- Add inline comments next to non-obvious decisions. Explain units, timeout and back-off derivation, `millis()` wraparound handling, buffer limits, and the protocol rules that govern parsing (Rad Pro command set, MQTT, HTTP, the service API). Cite the Arduino-ESP32 or ESP-IDF function and version when framework behavior drives the implementation. Skip comments that merely repeat an operation.
- Treat parameter and return documentation as required for existing code you edit as well as new code. Review every signature against its documentation, including lambdas and callbacks assigned to names.
- Keep decision logic hardware-independent so the host tests can cover it. Put timeouts, back-off, recovery decisions, parsing, payload formatting, and log redaction in host-compilable headers or classes (`*Policy.h`, `*Payload.h`, `*Protocol.h`, `*LogRedaction.h`). Keep USB, Wi-Fi, socket, and flash I/O in thin wrappers around them.
- Encapsulate state. Use anonymous namespaces for file-local helpers and state, `private` members for class-owned state, and `constexpr` for constants. Expose only what other modules need.
- Name methods in the context of their class. Drop repeated type, subsystem, and operation prefixes where the result remains unambiguous. Keep qualifiers that distinguish units, protocols, or contracts.
- Use fixed-width integer types for timestamps and protocol fields. Compute elapsed time wraparound-safe (`now - start >= interval`). Never compare an absolute `millis()` deadline with `<` or `>=`. Use `MillisDeadline::after()` and `MillisDeadline::pending()` from `lib/AppSupport/Runtime/MillisDeadline.h` instead.
- Bound every buffer, queue, header, payload, and sample history. Avoid unbounded `String` growth and repeated heap allocation in long-running loops; they fragment the heap on a device that runs for weeks.
- Never block the main loop or a network task without servicing the watchdog and MQTT keepalive. Give every USB, DNS, socket, and HTTP wait a bounded timeout. Use `CooperativePump::service()` for cooperative waits.
- Protect data shared between FreeRTOS tasks, USB host callbacks, and DNS callbacks with the existing synchronization primitives. Document which task owns each piece of shared state.
- Keep portal scripts as plain browser JavaScript loaded by `<script>` tags, one self-contained IIFE per page script. Do not add TypeScript, a bundler, a transpiler, or an npm runtime dependency. Treat the vendored `data/portal/js/jszip.min.js` as read-only.
- Look up portal text with `portalTranslate()`. Add every new UI string to both `data/portal/locales/en.json` and `data/portal/locales/de.json`.
- Keep portal assets small. They live in a 2 MB LittleFS partition and are served by the ESP32.
- Name files after the class or module they contain (`MqttPublisher.cpp`, `MqttPublisher.h`). Put new features in `lib/AppSupport/<Feature>/`. Name host tests `<snake_case_subject>_test.<cpp|js|py>`.
- When moving a declaration, move its documentation and explanatory comments with it.

## Testing Guidelines

- Use `python3 tools/run_host_tests.py` for verification. Use `--filter` while iterating and run the full suite before finishing.
- For every feature, fix, or behavior change, add or update tests in `test/host/`.
- New test files are discovered automatically by their `*_test.cpp`, `*_test.js`, or `*_test.py` name. If a C++ test needs implementation `.cpp` files, add them to `EXTRA_SOURCES` in `tools/run_host_tests.py`.
- Extend the shims in `test/host/include/` only as far as a test needs. Keep their signatures and semantics faithful to the real framework. Do not give a shim behavior the real API does not have.
- Framework patch tests (`*_test.py`) check the actual pinned framework source before and after patching. Keep that coverage when changing a patch in `cmake/`.
- Keep each test file under 1000 lines when practical. Split large suites by domain.
- Test observable behavior: published payloads, MQTT topics and discovery, Prometheus output, portal responses, persisted settings, recovery decisions, timeouts, and log redaction.
- Cover the edge cases of a long-running device: `millis()` wraparound, timeout boundaries, USB disconnect and reconnect, delayed or out-of-order detector replies, missing and real-zero readings, partial socket writes, and slow or failing servers.
- Host tests do not prove USB, Wi-Fi, or MQTT timing behavior on real hardware. For such changes, state in the summary whether the change was verified on a bridge with a detector attached.
- Never special-case a test name, device ID, firmware version, or hostname to make a test pass.

## Fix Quality Rules

- Fixes must always address the general behavior, not a specific device, detector model, firmware version, network, broker, server, or test case.
- Do not implement workarounds, cheats, allowlists, hard-coded device handling, or special-case logic to make one setup work.
- Do not hide a fault behind extra reboots, longer timeouts, more retries, catch-all resets, or swallowed errors without first understanding the cause.
- When you encounter existing workaround code or device-specific handling, rewrite it into general-purpose behavior when it is in scope for the change. Renaming, moving, or wrapping a workaround in a helper does not fix it.
- Derive behavior from the underlying contract: the Rad Pro command set and reply format, USB CDC host states, the MQTT and HTTP specifications, and each service's documented API.
- Before implementing a fix, locate the root cause. Reproduce the fault and read the serial and web logs, the stall diagnostics in `/bridge.json`, the stored crash logs, and the Home Assistant log archive. Extend the diagnostics when they cannot show the cause instead of guessing.
- When the pinned Arduino-ESP32 core or ESP-IDF is demonstrably wrong, patch it through a build-local copy in `cmake/` with a guard that stops the build on unexpected framework source. Document the patch in `README.md` and add a host test that exercises the real framework code. Never edit installed packages under `~/.platformio`.
- Keep changes to the vendored `components/` minimal, mark them with comments, and preserve the upstream license headers.
- Changes to the detector update path (`lib/AppSupport/RadProUpdate/`) can brick a Rad Pro device. Keep its guards and verification steps, and never loosen them to make an update pass.
- After fixing code, run the repo-owned tests. Do not modify tests just to make a workaround pass.

## Test Data And Privacy Rules

- Use synthetic data or minimal, sanitized excerpts of real detector replies, logs, crash reports, and log archive files.
- Remove Wi-Fi SSIDs and passwords, MQTT credentials, API keys and tokens, device IDs and serial numbers, IP and MAC addresses, hostnames, and precise coordinates before adding captured data to tests, docs, or commits.
- Prefer embedded test data in the test file over separate fixture files. Keep fixture names and labels generic.
- Do not commit configuration backups, personal log archives, or crash dumps from real devices.
- Replace personal values in screenshots before adding them to `docs/`.

## Commit And Pull Request Guidelines

- Work directly in the current checkout and current branch. Do not create task-specific Git branches or Git worktrees.
- This rule also applies when the current worktree is dirty. Preserve unrelated user changes and make scoped edits in place instead of creating a branch or worktree for isolation.
- Write commit messages as a short imperative summary, as in the existing history (`Bound HTTP headers and drain USB host teardown safely`). Use `docs:` or `chore:` prefixes for documentation-only or maintenance-only commits.
- Release commits use `Release <version>: <short imperative summary>`. Cut a release only when the user asks for one.
- For a release, update the version in `version.txt`, `BRIDGE_FIRMWARE_VERSION` in `platformio.ini`, `version` in `docs/web-install/manifest.json`, and the web installer line in `README.md`. Then run `pio run` and commit the regenerated `docs/web-install/firmware/latest/*.bin` and `firmware_<version>.zip` with the release.
- Local test builds may carry a suffix in `BRIDGE_FIRMWARE_VERSION` (`<version>-<topic>`). Remove it before a release.
- Push, tag, or publish GitHub releases only when the user asks.
- Keep merge or pull request summaries concise and include the verification that was run (host tests, build, hardware test).
- Attach screenshots for portal UI changes.

## Documentation Guidelines

- Keep the root `README.md` as the primary entry point for the project. Update its tables (project structure, serial console commands, LED fault codes) when the behavior they describe changes.
- Keep feature and service guides in `docs/*.md`, such as `docs/usb-recovery.md` and `docs/mqtt-home-assistant.md`.
- Keep scoped designs, acceptance criteria, and implementation plans in `docs/superpowers/specs/` and `docs/superpowers/plans/`.
- Update documentation alongside behavior or architecture changes so it does not drift behind the code.

## Licensing

- Code is GPL-3.0-or-later, documentation and images are CC-BY-SA-4.0, the case files are CERN-OHL-S-2.0, and the vendored components are Apache-2.0. `.reuse/dep5` is the source of truth.
- Add an SPDX header (`SPDX-FileCopyrightText` and `SPDX-License-Identifier`) to every new source file in the comment style of its neighbors. Add an entry to `.reuse/dep5` for new files that cannot carry a header or use a different license.
- The project is also offered under a separate commercial license (`COMMERCIAL-LICENSE.md`). Prefer permissively licensed dependencies (MIT, BSD, Apache-2.0), because copyleft third-party code would block that offering. Preserve upstream license notices.

## Security And Configuration Tips

- Keep secrets out of Git. Wi-Fi, MQTT, and service credentials are entered in the portal and stored on the device. Never hard-code or commit real values.
- Never log secrets. Route publisher logs through the existing `*LogRedaction` helpers and add redaction tests for new sensitive fields.
- Validate input at every boundary: portal requests (lengths, numeric ranges), detector replies, server responses, uploaded firmware images, and imported backups.
- Keep CSRF protection (`PortalSecurity`) on every state-changing portal endpoint and send the CSRF token from the portal scripts.
- Prefer certificate validation for new HTTPS endpoints, as the OpenSenseMap publisher does with its pinned root CA. If a connection must use `setInsecure()`, document why next to the call.
- Publishers send data only to services the user enabled. Document every outbound endpoint and the data it receives in `README.md` or `docs/`.
- Do not add telemetry, remote fetches, or external service dependencies without documenting them in `README.md` or `docs/`.
