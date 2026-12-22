// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#include "RadProUpdateService.h"
#include "Stm32Bootloader.h"
#include <ArduinoJson.h>
#include <mbedtls/sha256.h>
#include <algorithm>
#include <cerrno>

namespace
{
/** LittleFS path of the staged detector image. */
constexpr const char *kStagingFile = "/radpro-update.bin";
/** STM32 main flash base address; the application and its vector table start here. */
constexpr uint32_t kFlashBase = 0x08000000;
/** Flash page size used for erase and for the reserved settings page (bytes). */
constexpr size_t kPageSize = 0x800;
/** Baud rate for the STM32 ROM bootloader (bit/s), as in the upstream installer. */
constexpr uint32_t kBootloaderBaud = 57600;
/**
 * AN3155 transport over the UsbCdcHost firmware session, bound to one USB
 * connection generation so a re-enumerated device is never written to.
 * Records every exchanged byte in a SerialTrace for handshake diagnostics.
 */
class UsbTransport : public RadProUpdate::Transport
{
public:
    /**
     * @param usb        USB host with an active firmware session; must outlive the transport.
     * @param generation Connection generation captured at upload start.
     * @param trace      Receives the exchanged bytes; must outlive the transport.
     */
    UsbTransport(UsbCdcHost &usb, uint32_t generation, RadProUpdate::SerialTrace &trace)
        : usb_(usb), generation_(generation), trace_(trace) {}

    /**
     * @param data Bytes to send.
     * @param size Number of bytes.
     * @return False if the connection changed or the write failed.
     */
    bool write(const uint8_t *data, size_t size) override
    {
        trace_.sent(data, size);
        return usb_.connectionGeneration() == generation_ && usb_.firmwareWrite(data, size);
    }
    /**
     * Reads byte by byte within one total budget so the trace shows the bytes
     * that did arrive before a timeout (firmwareRead() reports only success).
     *
     * @param data    Destination buffer of at least @p size bytes.
     * @param size    Number of bytes to read.
     * @param timeout Maximum wait for all bytes (ms); elapsed time is wraparound-safe.
     * @return False on timeout or if the connection changed before or during the read.
     */
    bool read(uint8_t *data, size_t size, uint32_t timeout) override
    {
        const unsigned long started = millis();
        size_t count = 0;
        bool ok = usb_.connectionGeneration() == generation_;
        while (ok && count < size)
        {
            const unsigned long elapsed = millis() - started;
            ok = elapsed < timeout && usb_.firmwareRead(data + count, 1, timeout - elapsed);
            if (ok)
            {
                ++count;
            }
        }
        trace_.received(data, count);
        if (!ok)
        {
            trace_.timeout();
        }
        return ok && usb_.connectionGeneration() == generation_;
    }
    /** Discards bytes already received in the firmware session. */
    void drain() override { usb_.firmwareDrain(); }

    /**
     * @param even True for 8E1, false for 8N1; the baud rate stays at kBootloaderBaud.
     * @return False if the connection changed or the adapter refused the setting.
     */
    bool setEvenParity(bool even) override
    {
        return usb_.connectionGeneration() == generation_ && usb_.setFirmwareLineCoding(kBootloaderBaud, even);
    }

private:
    UsbCdcHost &usb_;
    uint32_t generation_;
    RadProUpdate::SerialTrace &trace_;
};
}

RadProUpdateService::RadProUpdateService(UsbCdcHost &usb, DeviceManager &manager, DeviceInfoStore &info)
    : usb_(usb), manager_(manager), info_(info) {}

bool RadProUpdateService::sameConnection() const
{
    return usb_.isConnected() && usb_.connectionGeneration() == generation_;
}

bool RadProUpdateService::beginUpload(const String &locale, String &error)
{
    if (ownsUsb())
    {
        error = "An update or bootloader recovery is active.";
        return false;
    }
    const auto snap = info_.snapshot();
    const auto *model = RadProUpdate::findModel(snap.model.c_str());
    const auto *image = model ? RadProUpdate::findImage(*model, locale.c_str()) : nullptr;
    if (!usb_.isConnected() || !snap.deviceId.length() || !model || !image ||
        !RadProUpdate::supportsFirmware(snap.firmware.c_str(), RadProUpdate::kVersion))
    {
        error = String("Requires a supported connected detector running stable Rad Pro 3.0.2 or later (3.x), not newer than ") +
                RadProUpdate::kVersion + ".";
        return false;
    }
    // Never include the final settings page in an update.
    if (image->size > model->flashSize - kPageSize || image->size % 4)
    {
        error = "Firmware image exceeds the application area.";
        return false;
    }
    if (upload_)
    {
        upload_.close();
    }
    if (LittleFS.totalBytes() - LittleFS.usedBytes() < image->size + 8192)
    {
        error = "Insufficient staging space. Cancel the previous upload first.";
        return false;
    }
    upload_ = LittleFS.open(kStagingFile, "w");
    if (!upload_)
    {
        error = "Could not create firmware staging file.";
        return false;
    }
    model_ = model;
    image_ = image;
    generation_ = usb_.connectionGeneration();
    deviceId_ = snap.deviceId;
    uploaded_ = 0;
    progress_ = 0;
    lastUploadMs_ = millis();
    error_ = "";
    phase_ = "uploading";
    return true;
}

bool RadProUpdateService::uploadChunk(size_t offset, const uint8_t *data, size_t size, String &error)
{
    if (busy_ || !upload_ || !image_ || !sameConnection() || offset != uploaded_ ||
        !size || size > 3072 || size > image_->size - uploaded_)
    {
        error = "Invalid chunk, offset, or changed USB connection.";
        return false;
    }
    // File::write() is fwrite() on the LittleFS VFS (Arduino-ESP32 3.3.12 VFSFileImpl); a short
    // count means the VFS write failed and errno holds the LittleFS error mapped by esp_littlefs.
    // newlib buffers the stream, so the failing flash write may belong to bytes of an earlier chunk.
    errno = 0;
    if (upload_.write(data, size) != size)
    {
        const int writeErrno = errno;
        // Measure space while the partial file still exists, i.e. the state the write failed in.
        const size_t totalBytes = LittleFS.totalBytes();
        const size_t usedBytes = LittleFS.usedBytes();
        char message[RadProUpdate::kStagingWriteErrorSize];
        RadProUpdate::formatStagingWriteError(message, sizeof(message), uploaded_, image_->size, writeErrno,
                                              writeErrno ? strerror(writeErrno) : nullptr,
                                              totalBytes > usedBytes ? totalBytes - usedBytes : 0, totalBytes);
        error = message;
        // The protocol cannot resume a partial upload: the page always starts over with begin.
        // Drop the file now so the status shows the failure instead of an upload that stalls
        // until the 120 s expiry, and so LittleFS space is free for the next attempt.
        discardUpload(error);
        return false;
    }
    uploaded_ += size;
    lastUploadMs_ = millis();
    if (uploaded_ == image_->size)
    {
        upload_.close();
        phase_ = "staged";
    }
    return true;
}

bool RadProUpdateService::validateImage(String &error)
{
    File file = LittleFS.open(kStagingFile, "r");
    if (!file || file.size() != image_->size)
    {
        error = "Firmware upload is incomplete.";
        return false;
    }
    mbedtls_sha256_context context;
    mbedtls_sha256_init(&context);
    // Second argument 0 selects SHA-256 (1 would be SHA-224).
    bool hashed = mbedtls_sha256_starts(&context, 0) == 0;
    uint8_t buffer[1024], digest[32] = {};
    size_t count = 0;
    while (hashed && count < image_->size)
    {
        const size_t n = file.read(buffer, std::min(sizeof(buffer), image_->size - count));
        if (!n)
        {
            break;
        }
        hashed = mbedtls_sha256_update(&context, buffer, n) == 0;
        count += n;
    }
    hashed = hashed && mbedtls_sha256_finish(&context, digest) == 0;
    mbedtls_sha256_free(&context);
    if (!hashed)
    {
        error = "Could not calculate the firmware checksum.";
        return false;
    }
    char hex[65];
    for (size_t i = 0; i < 32; ++i)
    {
        snprintf(hex + i * 2, 3, "%02x", digest[i]);
    }
    if (count != image_->size || strcmp(hex, image_->sha256) != 0)
    {
        error = String("SHA-256 mismatch: use the official ") + RadProUpdate::kVersion + " image for this model and language.";
        return false;
    }
    return true;
}

bool RadProUpdateService::start(String &error)
{
    if (busy_ || !image_ || !sameConnection() || uploaded_ != image_->size)
    {
        error = "No complete upload for the current USB connection.";
        return false;
    }
    if (!validateImage(error))
    {
        return false;
    }
    // Called on the application task, before launching the worker.
    if (!recoveryRequired_)
    {
        resumeManager_ = manager_.enabled();
    }
    manager_.stop();
    busy_ = true;
    done_ = false;
    progress_ = 0;
    error_ = "";
    phase_ = "connecting";
    if (xTaskCreate(task, "radpro_update", 8192, this, 3, nullptr) != pdPASS)
    {
        busy_ = false;
        phase_ = "failed";
        if (!recoveryRequired_ && resumeManager_)
        {
            manager_.start();
        }
        error = "Could not start update task.";
        error_ = error;
        return false;
    }
    return true;
}

bool RadProUpdateService::cancel(String &error)
{
    if (ownsUsb())
    {
        error = "Flashing cannot be cancelled. Retry the staged image or use the upstream installer for recovery.";
        return false;
    }
    discardUpload("");
    return true;
}

void RadProUpdateService::discardUpload(const String &reason)
{
    if (upload_)
    {
        upload_.close();
    }
    LittleFS.remove(kStagingFile);
    image_ = nullptr;
    uploaded_ = 0;
    phase_ = "idle";
    error_ = reason;
}

void RadProUpdateService::poll()
{
    if (busy_ && done_)
    {
        busy_ = false;
        done_ = false;
        if (!recoveryRequired_)
        {
            info_.clearLiveData();
            if (resumeManager_)
            {
                manager_.start();
            }
        }
    }
    if (RadProUpdate::recoverySessionEnded(busy_, recoveryRequired_, sameConnection()))
    {
        // Should the detector still be in its ROM bootloader, polling cannot change its flash: erase and
        // write need a command with its complement byte plus a checksummed address, not ASCII requests.
        recoveryRequired_ = false;
        discardUpload(String("The USB connection changed, so the failed update cannot be retried. Start it again. Last error: ") +
                      error_);
        info_.clearLiveData();
        if (resumeManager_)
        {
            manager_.start();
        }
    }
    if (!ownsUsb() && upload_ && millis() - lastUploadMs_ > 120000)
    {
        discardUpload("Upload expired; select the firmware again.");
    }
}

void RadProUpdateService::task(void *arg)
{
    static_cast<RadProUpdateService *>(arg)->run();
    vTaskDelete(nullptr);
}

void RadProUpdateService::run()
{
    const bool success = flash(error_);
    usb_.endFirmwareSession();
    if (success)
    {
        recoveryRequired_ = false;
        LittleFS.remove(kStagingFile);
        phase_ = "complete";
    }
    else
    {
        phase_ = "failed";
    }
    done_ = true;
}

bool RadProUpdateService::readLine(String &line, uint32_t timeout)
{
    line = "";
    const unsigned long started = millis();
    while (millis() - started < timeout && line.length() < 256 && sameConnection())
    {
        uint8_t c;
        if (!usb_.firmwareRead(&c, 1, 100))
        {
            continue;
        }
        if (c == '\n' && line.length())
        {
            line.trim();
            return true;
        }
        if (c != '\r')
        {
            line += static_cast<char>(c);
        }
    }
    return false;
}

bool RadProUpdateService::queryIdentity(String &error)
{
    usb_.firmwareDrain();
    const char *query = "GET deviceId\r\n";
    String line;
    if (!usb_.firmwareWrite(reinterpret_cast<const uint8_t *>(query), strlen(query)) ||
        !readLine(line, 4000))
    {
        error = "Detector identity request failed.";
        return false;
    }
    const String prefix = String("OK ") + model_->name + ";";
    const String suffix = String(";") + deviceId_;
    if (!line.startsWith(prefix) || !line.endsWith(suffix))
    {
        error = "Detector identity changed; update stopped.";
        return false;
    }
    return true;
}

bool RadProUpdateService::flash(String &error)
{
    if (!sameConnection() || !usb_.beginFirmwareSession())
    {
        error = "Could not reserve the connected USB detector.";
        return false;
    }
    if (!recoveryRequired_)
    {
        if (!queryIdentity(error))
        {
            return false;
        }
        const char *command = "START bootloader\r\n";
        String line;
        // Once sent, a lost ACK may still mean the detector entered its bootloader.
        recoveryRequired_ = true;
        if (!usb_.firmwareWrite(reinterpret_cast<const uint8_t *>(command), strlen(command)) ||
            !readLine(line, 3000) || line != "OK")
        {
            error = "Bootloader entry was not acknowledged. Retry or use the upstream installer.";
            return false;
        }
        delay(500);
    }
    if (!usb_.setFirmwareLineCoding(kBootloaderBaud, true))
    {
        error = "USB adapter cannot configure 57600 baud, 8E1.";
        return false;
    }
    const bool gq = !model_->extendedErase;
    if (gq)
    {
        if (!usb_.setFirmwareSignals(false, false))
        {
            error = "Could not select GQ bootloader.";
            return false;
        }
        delay(50);
        if (!usb_.setFirmwareSignals(false, true))
        {
            error = "Could not reset GQ detector.";
            return false;
        }
        delay(500);
    }
    trace_.clear();
    UsbTransport transport(usb_, generation_, trace_);
    RadProUpdate::Stm32Bootloader bootloader(transport);
    const RadProUpdate::Handshake handshake = bootloader.connect(model_->productId);
    if (handshake != RadProUpdate::Handshake::Ready)
    {
        const bool synced = handshake != RadProUpdate::Handshake::NoSync;
        char message[RadProUpdate::kHandshakeErrorSize];
        RadProUpdate::formatHandshakeError(message, sizeof(message), synced, model_->productId, trace_.text(), usb_.connectedVid(),
                                           usb_.connectedPid(), usb_.adapterVersion());
        error = message;
        return false;
    }
    File file = LittleFS.open(kStagingFile, "r");
    if (!file)
    {
        error = "Firmware staging file is unavailable.";
        return false;
    }
    // Probe read access before erasing. Never unprotect or mass erase a detector.
    uint8_t buffer[256], verify[256];
    if (!bootloader.readBlock(kFlashBase, verify, sizeof(verify)))
    {
        error = "Flash read access failed; read-protected devices require the upstream installer.";
        return false;
    }
    phase_ = "erasing";
    const size_t pages = (image_->size + kPageSize - 1) / kPageSize;
    for (size_t page = 0; page < pages; ++page)
    {
        if (!bootloader.erasePage(page, model_->extendedErase))
        {
            error = "Page erase failed. Keep power connected and retry the staged image.";
            return false;
        }
        progress_ = (page + 1) * 20 / pages;
        delay(1);
    }
    phase_ = "writing";
    // Vector table last: never start a partially written application.
    size_t written = 0;
    for (size_t end = (image_->size + 255) / 256 * 256; end; end -= 256)
    {
        const size_t offset = end - 256;
        const size_t size = std::min<size_t>(256, image_->size - offset);
        if (!file.seek(offset) || file.read(buffer, size) != size ||
            !bootloader.writeBlock(kFlashBase + offset, buffer, size) ||
            !bootloader.readBlock(kFlashBase + offset, verify, size) || memcmp(buffer, verify, size) != 0)
        {
            error = "Flash write/readback verification failed. Keep power connected and retry the staged image.";
            return false;
        }
        written += size;
        progress_ = 20 + written * 75 / image_->size;
        delay(1);
    }
    phase_ = "restarting";
    if (gq)
    {
        if (!usb_.setFirmwareSignals(true, false))
        {
            error = "GQ application reset failed.";
            return false;
        }
        delay(50);
        if (!usb_.setFirmwareSignals(true, true))
        {
            error = "GQ application reset failed.";
            return false;
        }
    }
    else if (!bootloader.go(kFlashBase))
    {
        error = "Application start failed.";
        return false;
    }
    if (!usb_.setFirmwareLineCoding(115200, false))
    {
        error = "Could not restore serial settings.";
        return false;
    }
    delay(2000);
    if (!queryIdentity(error))
    {
        return false;
    }
    // Also confirm the installed version/locale; matching identity alone is insufficient.
    const char *query = "GET deviceId\r\n";
    String line;
    usb_.firmwareDrain();
    if (!usb_.firmwareWrite(reinterpret_cast<const uint8_t *>(query), strlen(query)) ||
        !readLine(line, 4000) || line.indexOf(String(";Rad Pro ") + RadProUpdate::kVersion + "/" + image_->locale + ";") < 0)
    {
        error = "Installed firmware version could not be confirmed.";
        return false;
    }
    progress_ = 100;
    return true;
}

String RadProUpdateService::statusJson() const
{
    JsonDocument doc;
    const auto snap = info_.snapshot();
    const auto *model = RadProUpdate::findModel(snap.model.c_str());
    doc["model"] = snap.model;
    doc["firmware"] = snap.firmware;
    // Language of the running firmware; the portal preselects the matching image.
    doc["locale"] = snap.locale;
    doc["version"] = RadProUpdate::kVersion;
    doc["supported"] = usb_.isConnected() && snap.deviceId.length() && model &&
                       RadProUpdate::supportsFirmware(snap.firmware.c_str(), RadProUpdate::kVersion);
    doc["busy"] = busy();
    doc["recoveryRequired"] = recoveryRequired_.load();
    doc["phase"] = phase_.load();
    doc["progress"] = progress_.load();
    doc["uploaded"] = uploaded_;
    doc["expected"] = image_ ? image_->size : 0;
    if (!busy_ || done_)
    {
        doc["error"] = error_;
    }
    if (model)
    {
        JsonArray locales = doc["locales"].to<JsonArray>();
        char filename[RadProUpdate::kMaxDownloadUrlSize];
        char url[RadProUpdate::kMaxDownloadUrlSize];
        for (const auto &image : RadProUpdate::images)
        {
            // Skip other models and (never expected with kMaxDownloadUrlSize) names that do not fit.
            if (strcmp(image.environment, model->environment) ||
                !RadProUpdate::formatFilename(image, filename, sizeof(filename)) ||
                !RadProUpdate::formatDownloadUrl(image, url, sizeof(url)))
            {
                continue;
            }
            JsonObject entry = locales.add<JsonObject>();
            entry["locale"] = image.locale;
            entry["size"] = image.size;
            // ArduinoJson copies char arrays, so the buffers may be reused for the next entry.
            entry["filename"] = filename;
            entry["url"] = url;
        }
    }
    String json;
    serializeJson(doc, json);
    return json;
}
