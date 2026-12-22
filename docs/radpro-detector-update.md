# RadPro detector firmware updates (experimental)

The **RadPro Detector Update** menu entry updates the connected radiation detector.
The existing **Firmware Update** entry updates the ESP32 bridge.

This implementation targets **Rad Pro 3.2**. It has been tested on one FS-5000
(3.1.1 to 3.2, German); the other models still require physical testing.

| Detector | Through this bridge | Prerequisite / alternative |
| --- | --- | --- |
| Bosean FS-5000 | Implemented; tested once (3.1.1 to 3.2) | Stable Rad Pro 3.0.2+ (3.x), supported USB serial adapter |
| Bosean FS-600, FS-1000 | Implemented; hardware validation pending | Stable Rad Pro 3.0.2+ (3.x), supported USB serial adapter |
| GQ GMC-800 | Implemented; hardware validation pending | Stable Rad Pro 3.0.2+ (3.x); CH340 DTR/RTS control required |
| GQ GMC-800V2 | Unavailable | Reports its own model name; upstream installs it through its USB drive bootloader |
| FNIRSI GC-01 / JOY-IT JT-RAD01 | Unavailable | Upstream vendor USB drive installation procedure; hardware variants need different images |
| FNIRSI GC-03 | Unavailable | Upstream vendor USB drive installation procedure |
| FS2011 / YT-203B | Unavailable | External programmer and the hardware-specific installation guide |

The FNIRSI installation guides explicitly require Windows 10/11. Their bootloaders
are not standard serial STM32 ROM bootloaders. The current bridge only has a serial
USB host driver; telemetry compatibility does not imply flashing compatibility.
GQ stock-firmware installation, arbitrary custom binaries, test builds, readout
unprotection and factory reset are intentionally outside this updater's scope.

## Versions and automatic download

The page shows three versions:

- **Firmware**: what the detector reports in `GET deviceId`.
- **Latest Rad Pro release**: the newest stable release on GitHub
  (`https://api.github.com/repos/Gissio/radpro/releases/latest`; drafts and
  prereleases are excluded).
- **Installable via bridge**: the release of the compiled image catalog
  (`RadProUpdate::kVersion` in `lib/AppSupport/RadProUpdate/FirmwareCatalog.h`).

The bridge only flashes images whose exact size and SHA-256 are compiled into
its firmware. When upstream publishes a newer release than the catalog, the page
says so; the new release becomes installable with a bridge firmware update after
its images and the upstream flash procedure have been checked. The bridge never
installs a release older than the one running on the detector, because an older
release cannot be assumed to understand settings and data log pages written by
a newer one. Reinstalling the same release, for example to change the language,
is allowed.

**Download & install automatically** fetches the image for the selected
language in the browser from the upstream installer repository, pinned to the
catalog commit:
`https://raw.githubusercontent.com/Gissio/radpro-installer/<kSourceCommit>/<model>/firmware/radpro-<model>-<language>-<version>.bin`.
The link keeps working after upstream moves on, unlike the GitHub Pages
installer, which only hosts the current release. The browser then uploads the
file through the same path as a manual upload, and the bridge verifies it.

### Data flow

The bridge itself makes no request for this feature. The browser that shows the
portal sends two plain `GET` requests to GitHub: one to `api.github.com` when the
page opens, and one to `raw.githubusercontent.com` when the automatic install
starts. They carry no cookies and no `Referer`. As for any cross-origin request,
GitHub receives the browser's public IP address, its user agent and the `Origin`
header, which contains the portal address (for example the bridge's LAN IP).
Unauthenticated GitHub API clients are limited to 60 requests per hour per IP;
when the check fails, the page reports the latest version as unknown and the
installation stays available. If the browser has no internet access, use the
manual upload.

## Manual test

1. Install both the ESP32 firmware and its matching LittleFS web assets.
2. Open `/radpro-update` on the bridge and verify the detected model/firmware
   and the latest and installable versions.
3. Choose a firmware language (the detector's current language is preselected)
   and accept the Rad Pro terms and installation confirmation.
4. Click **Download & install automatically**, or open **Manual upload**,
   download the linked official `.bin` file, select that same file and click
   **Upload & install on detector**. Keep both devices powered and connected.
5. Wait for **Rad Pro 3.2 verified**. The FS-5000 restarts switched off, so its
   display stays dark: hold its OK key to switch it on, then check that telemetry
   resumes.

The browser uploads small, ordered chunks to a LittleFS staging file. No detector
commands are sent by upload or cancel. The server checks the full file against a
compiled size/SHA-256 catalog before reserving USB or entering the bootloader.
The catalog pins 124 model/language images from the upstream installer at commit
`8a8c3bb0a6aa56a0d3e21b068825408f2ff0fef6`; these are hashes, not upstream signatures.
An image from another release, model, or language is rejected.

## Updating the catalog to a new Rad Pro release

1. Read the upstream release notes and the `radpro-installer` diff since
   `kSourceCommit`. The serial flash procedure (identity reply, `START bootloader`,
   57600 baud 8E1, page erase, settings page, GQ control lines) must be unchanged.
2. Run `python3 tools/update_radpro_catalog.py --commit <radpro-installer commit>`.
   It downloads every image of the models in `UpdatePolicy.h`, hashes it and
   rewrites the generated block of `FirmwareCatalog.h`.
3. Run the host tests and `pio run`, then test on hardware before a release.

Before erasing, the bridge rechecks the detector identity, checks the STM32
product ID and probes read access. It uses 57600 baud / 8E1 and falls back to
8N1 when the chip ID reply is unreadable: Rad Pro jumps to the ROM bootloader
without resetting its serial port, so the ROM can keep answering without a
parity bit (seen on an FS-5000 with Rad Pro 3.1.1). The chip ID has to match in
either format. The update erases only the pages covered by the firmware, writes
blocks in reverse order (vector table last), and reads every block back. No mass
erase or readout-unprotect command is implemented. The detector's settings and
log pages are not deliberately erased, matching the upstream installer's
non-factory-reset flow; back up important data beforehand.

Telemetry and outgoing measurement publishers pause while flashing. USB recovery
restarts, bridge OTA, portal restart and application-settings POSTs are inhibited
during the relevant update state. The portal remains available for progress.

## Failure / recovery

An upload can be discarded before flashing. Incomplete uploads expire after two
minutes. If the bridge cannot store a chunk, it deletes the partial staging file
at once and reports `Staging write failed at byte <n> of <size> (errno <e>: <text>;
LittleFS <free> of <total> bytes free).` The page then states that the detector
was not changed, so the installation can simply be started again. The web log
keeps every refused step as `[RadProUpdate] <step> refused: <message>`; include
that line when you report a repeated staging failure.
Flashing cannot be cancelled after bootloader entry. Following an error,
the portal retains the verified staged file and offers **Retry staged firmware**
when the original USB connection is still present. Telemetry remains paused while
the detector may be in its bootloader. Never substitute a different detector on
that connection: a disconnect/reconnect invalidates the upload session. The
bridge then releases the detector, resumes telemetry and keeps the last error on
the page; start the update again from the beginning.

After `START bootloader` is acknowledged, Rad Pro switches off the display and
jumps to the STM32 system bootloader. If the bridge then gets no valid answer,
it stops before any erase with `Bootloader did not answer the sync byte …` or
`Bootloader did not report chip ID 0x… . No erase was issued.` The message also
contains the bytes exchanged (`>` sent, `<` received, hex, `<timeout` for a
missing reply) and the USB adapter with its CH34x chip version. The detector
application is still intact, but the detector stays in its bootloader with the
display off and does not react to its keys. Retry from the page, or unplug the
USB cable: in the one case seen so far, an FS-5000 ran its old firmware again
after it was plugged into a computer. The official web installer may not
recognize a detector in this state, because it expects the chip ID in 8E1; it
works again once Rad Pro runs.

If retry cannot recover the detector, connect it directly to a computer and use
the official web installer or the hardware-specific recovery guide. Bridge resets
or power loss during a detector update can require that external recovery route.
A bridge restart also ends the retry session, because the recovery state is not
kept across restarts.

## Sources and validation

- [Rad Pro 3.2 release](https://github.com/Gissio/radpro/releases/tag/3.2)
- [Upstream serial installer and flash geometry](https://github.com/Gissio/radpro-installer/blob/8a8c3bb0a6aa56a0d3e21b068825408f2ff0fef6/index.html)
- [Device guides at 3.2](https://github.com/Gissio/radpro/tree/3.2/docs/devices)
- [Rad Pro version and identity strings](https://github.com/Gissio/radpro/blob/3.2/platform.io/src/system/system.h)
- [Espressif CH34x control-line polarity](https://github.com/espressif/esp-usb/blob/master/host/class/cdc/usb_host_ch34x_vcp/usb_host_ch34x_vcp.c)

Run `python3 tools/run_host_tests.py` for native protocol/policy and portal workflow
checks, and build application and LittleFS with PlatformIO. Those checks do not
prove physical erase/write/reset behavior on the four detector models.
