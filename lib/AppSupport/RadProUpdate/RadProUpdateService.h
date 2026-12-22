// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <Arduino.h>
#include <LittleFS.h>
#include <atomic>
#include "DeviceManager.h"
#include "DeviceInfo/DeviceInfoStore.h"
#include "FirmwareCatalog.h"
#include "SerialTrace.h"

/**
 * Guarded Rad Pro detector firmware update. The portal uploads a pinned image
 * (FirmwareCatalog) into the LittleFS staging file `/radpro-update.bin`; start()
 * verifies its size and SHA-256, then a FreeRTOS worker task enters the
 * detector bootloader with `START bootloader`, flashes it over the STM32 ROM
 * protocol (AN3155) with per-block readback verification, and confirms the new
 * version through `GET deviceId`.
 *
 * Safety guards (do not loosen): supported model and firmware only, identity
 * re-checked on the same USB connection generation, chip ID checked before any
 * erase, read access probed before erasing, the last flash page (settings)
 * never written, vector table written last.
 *
 * Threading: all public methods except the atomic accessors run on the Arduino
 * loop task (portal handlers and loop()); the worker task owns USB and the
 * staged image while busy() is true and reports through the atomic fields.
 */
class RadProUpdateService
{
public:
    /**
     * All references must outlive this object.
     *
     * @param usb     USB host providing the firmware session transport.
     * @param manager Detector command client to stop while flashing.
     * @param info    Source of the detector identity; live data is cleared after an update.
     */
    RadProUpdateService(UsbCdcHost &usb, DeviceManager &manager, DeviceInfoStore &info);

    /**
     * Starts a new staged upload for the connected detector. Requires a
     * supported model running stable Rad Pro 3.x (at least 3.0.2 and not newer
     * than RadProUpdate::kVersion), a pinned image for @p locale that leaves the
     * last flash page free, and LittleFS space for the image plus 8 KiB.
     * Truncates the staging file.
     *
     * @param locale Firmware language code (e.g. "en").
     * @param error  Receives a user-facing message on failure.
     * @return False when the preconditions fail or the file cannot be created.
     */
    bool beginUpload(const String &locale, String &error);

    /**
     * Appends one chunk to the staging file. Chunks must arrive in order on the
     * same USB connection. The upload becomes "staged" when the last byte of
     * the pinned image size has been written. A failed LittleFS write discards
     * the upload (phase "idle", staging file deleted) and keeps the message,
     * with errno and free LittleFS space, as the status error.
     *
     * @param offset Byte offset of the chunk; must equal the bytes uploaded so far.
     * @param data   Chunk bytes; must not be null.
     * @param size   Chunk length, 1..3072 bytes, not beyond the image size.
     * @param error  Receives a user-facing message on failure.
     * @return False for an invalid chunk, a changed USB connection or a write error.
     */
    bool uploadChunk(size_t offset, const uint8_t *data, size_t size, String &error);

    /**
     * Verifies the complete staged image (size and SHA-256; reads the whole
     * file on the calling task), stops DeviceManager polling, and launches the
     * "radpro_update" worker task (8 KiB stack, priority 3).
     *
     * @param error Receives a user-facing message on failure.
     * @return False if no complete upload exists for this connection, the
     *         image does not match its pin, or the task cannot be created.
     */
    bool start(String &error);

    /**
     * Discards the staged upload and deletes the staging file. Refused while
     * flashing or while bootloader recovery is required.
     *
     * @param error Receives a user-facing message on failure.
     * @return True when the upload was discarded.
     */
    bool cancel(String &error);

    /**
     * Called every Arduino loop iteration. Hands USB back after the worker
     * finished (restarting DeviceManager when it was running and no recovery
     * is required), ends a recovery whose USB connection is gone, keeping its
     * error for the status page, and cancels an upload idle for more than
     * 120 s (wraparound-safe).
     */
    void poll();

    /**
     * @return True while the worker task is flashing or has not been reaped by poll().
     */
    bool busy() const { return busy_.load(); }

    /**
     * @return True while flashing or while the detector may be stuck in its
     *         bootloader after a failed update; normal polling must stay off.
     */
    bool ownsUsb() const { return busy_ || recoveryRequired_; }

    /**
     * @return True while a bridge OTA update must be refused: USB is owned or a
     *         detector image is being uploaded or staged.
     */
    bool blocksBridgeUpdate() const
    {
        return ownsUsb() || strcmp(phase_.load(), "uploading") == 0 || strcmp(phase_.load(), "staged") == 0;
    }

    /**
     * Builds the portal status document: model, firmware, firmware locale, the
     * catalog release (`version`), support flag, phase, progress (0..100),
     * upload counters, the last error while no worker is running, and the
     * available locales with commit-pinned upstream download links.
     *
     * @return JSON object text.
     */
    String statusJson() const;

private:
    /**
     * FreeRTOS task entry; runs run() and deletes the task.
     *
     * @param arg The RadProUpdateService instance.
     */
    static void task(void *arg);

    /**
     * Worker task body: flashes, always ends the USB firmware session, removes
     * the staging file on success, and publishes the final phase.
     */
    void run();

    /**
     * Performs the update on the worker task. Blocks for the whole flash
     * sequence; every USB read has a bounded timeout and fails when the USB
     * connection generation changes. Sets recoveryRequired_ once
     * `START bootloader` has been sent; only a fully verified update clears it.
     * Records the bootloader bytes in trace_.
     *
     * @param error Receives a user-facing message on failure. A failed sync or
     *              Get ID names the step, the serial trace and the USB adapter
     *              (RadProUpdate::formatHandshakeError()).
     * @return True when the new firmware reports the expected version and locale.
     */
    bool flash(String &error);

    /**
     * Reads one text line from the firmware session.
     *
     * @param line    Receives the trimmed line without CR/LF; cleared first.
     * @param timeout Maximum total wait (ms); polled in 100 ms reads.
     * @return False on timeout, after 256 characters without a line feed, or
     *         when the USB connection changed.
     */
    bool readLine(String &line, uint32_t timeout);

    /**
     * Sends `GET deviceId` and requires the reply `OK <model>;...;<deviceId>`
     * to match the model and device ID captured at upload start (4000 ms timeout).
     *
     * @param error Receives a user-facing message on failure.
     * @return True when the same detector answered.
     */
    bool queryIdentity(String &error);

    /**
     * @return True while USB is connected with the same connection generation
     *         as when the upload started.
     */
    bool sameConnection() const;

    /**
     * Hashes the staging file with SHA-256 and compares size and digest with
     * the pinned image. Blocking LittleFS read of the whole image.
     *
     * @param error Receives a user-facing message on failure.
     * @return True when the file matches the pin exactly.
     */
    bool validateImage(String &error);

    /**
     * Closes and deletes the staging file and returns to phase "idle". Must not
     * be called while ownsUsb() is true, because the worker reads the file then.
     *
     * @param reason Status error to keep until the next upload starts; empty for none.
     */
    void discardUpload(const String &reason);
    UsbCdcHost &usb_;
    DeviceManager &manager_;
    DeviceInfoStore &info_;
    const RadProUpdate::Model *model_ = nullptr;
    const RadProUpdate::FirmwareImage *image_ = nullptr;
    String deviceId_;
    uint32_t generation_ = 0;
    File upload_;
    size_t uploaded_ = 0;
    unsigned long lastUploadMs_ = 0;
    bool resumeManager_ = false;
    String error_;
    std::atomic<bool> busy_{false};
    std::atomic<bool> done_{false};
    std::atomic<bool> recoveryRequired_{false};
    std::atomic<const char *> phase_{"idle"};
    std::atomic<size_t> progress_{0};
    // Bootloader handshake bytes of the last flash attempt; written only by the worker task while busy_.
    // A member rather than a local keeps its 160 bytes off the 8 KiB worker stack.
    RadProUpdate::SerialTrace trace_;
};
