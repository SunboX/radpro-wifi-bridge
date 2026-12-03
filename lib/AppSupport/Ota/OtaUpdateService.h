/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <vector>
#include <WiFiClient.h>
#include <esp_ota_ops.h>
#include <esp_partition.h>

class DeviceManager;
class UsbCdcHost;
class MqttPublisher;
class OpenSenseMapPublisher;
class GmcMapPublisher;
class RadmonPublisher;
class SafecastPublisher;

/**
 * Writes a bridge firmware bundle described by an ESP Web Tools manifest: the
 * application image goes to the next OTA partition, data images (LittleFS) to
 * the "spiffs" data partition. Bootloader and partition-table parts are
 * accepted but skipped. Parts are streamed one at a time.
 *
 * Not synchronized. WiFiPortalService drives it from HTTP upload handlers on
 * the Arduino loop task or from its remote-fetch OTA task, and polls status()
 * from the loop task.
 */
class OtaUpdateService
{
public:
    /** Progress snapshot returned by status(). */
    struct Status
    {
        bool busy = false;          ///< Update started and not yet finished or reset.
        bool needsReboot = false;   ///< finish() succeeded; reboot to activate.
        String lastError;           ///< Last failure message; empty if none.
        size_t partsCompleted = 0;  ///< Parts finalized, including skipped ones.
        size_t partsTotal = 0;      ///< Parts listed in the manifest.
        String targetVersion;       ///< Manifest `version`.
    };

    /**
     * Parses the manifest and starts a new update. Uses `builds[0].parts`;
     * marks bootloader and partition-table parts as skipped.
     *
     * @param manifestJson ESP Web Tools manifest JSON.
     * @return False if an update is already running or the manifest is invalid;
     *         see status().lastError.
     */
    bool begin(const String &manifestJson);

    /**
     * Starts writing the next part. Firmware parts begin an ESP-IDF OTA write
     * (esp_ota_begin()) on the next update partition; data parts unmount
     * LittleFS and erase the target range first (blocking flash erase,
     * proportional to @p size).
     *
     * @param path   Manifest path of a part not yet received.
     * @param offset Manifest flash offset; unused, the partition table decides.
     * @param size   Exact image size in bytes; must fit the target partition.
     * @return False on any error; see status().lastError.
     */
    bool beginPart(const String &path, uint32_t offset, size_t size);

    /**
     * Writes the next chunk of the active part sequentially. Skipped parts
     * accept and discard data.
     *
     * @param data Chunk bytes; must not be null unless @p len is 0.
     * @param len  Chunk length in bytes; the total must not exceed the size
     *             passed to beginPart().
     * @return False if no part is active, the chunk overflows, or flash
     *         writing failed.
     */
    bool writePartChunk(const uint8_t *data, size_t len);

    /**
     * Completes the active part after exactly the announced number of bytes;
     * firmware parts are validated by esp_ota_end().
     *
     * @return False on size mismatch or image validation failure.
     */
    bool finalizePart();

    /**
     * Completes the update once every non-skipped part was received and sets
     * the new OTA partition as boot partition. Does not reboot.
     *
     * @return False if parts are missing, a part is still active, or the boot
     *         partition could not be set.
     */
    bool finish();

    /**
     * Forgets the update state, including the last error. Does not abort an
     * open esp_ota handle or remount LittleFS.
     */
    void reset();

    /**
     * Stops the update. Note that reset() also clears the stored @p message.
     *
     * @param message Failure description.
     */
    void abort(const String &message);

    /**
     * @return Copy of the current progress and error state.
     */
    Status status() const;

    /**
     * Prepares the bridge for a firmware update: stops detector polling and
     * the USB host and pauses all publishers. Called once per update on the
     * Arduino loop task through the portal's OTA start callback; a second call
     * while @p updateFlag is set does nothing. The pause lasts until reboot.
     *
     * @param deviceManager Detector command client to stop.
     * @param usbHost       USB host to stop.
     * @param mqtt          MQTT publisher to pause.
     * @param osem          OpenSenseMap publisher to pause.
     * @param gmc           GMCMap publisher to pause.
     * @param radmon        Radmon publisher to pause.
     * @param safecast      Safecast publisher to pause.
     * @param updateFlag    Bridge-wide "update in progress" flag; set to true.
     */
    static void EnterUpdateMode(DeviceManager &deviceManager,
                                UsbCdcHost &usbHost,
                                MqttPublisher &mqtt,
                                OpenSenseMapPublisher &osem,
                                GmcMapPublisher &gmc,
                                RadmonPublisher &radmon,
                                SafecastPublisher &safecast,
                                bool &updateFlag);

private:
    struct PartInfo
    {
        String path;
        uint32_t offset = 0;
        bool received = false;
        bool isFirmware = false;
        bool skip = false;
    };

    struct ActivePart
    {
        PartInfo *info = nullptr;
        uint32_t offset = 0;
        size_t expectedSize = 0;
        size_t written = 0;
        bool isOta = false;
        esp_ota_handle_t otaHandle = 0;
        const esp_partition_t *partition = nullptr;
        bool skip = false;
    };

    /**
     * Erases flash with esp_flash_erase_region(), rounding @p size up to whole
     * 4 KiB sectors. Blocks for the duration of the erase.
     *
     * @param offset Absolute flash address; must be sector aligned.
     * @param size   Bytes to erase.
     * @return False on erase failure; lastError_ is set.
     */
    bool eraseRegion(uint32_t offset, size_t size);

    /**
     * Unmounts LittleFS once per update before its partition is overwritten.
     *
     * @param offset Absolute flash address of the target partition.
     * @param path   Manifest path of the part.
     * @return Always true.
     */
    bool ensureFsUnmounted(uint32_t offset, const String &path);

    /**
     * @param offset Manifest flash offset (unused).
     * @param path   Manifest path of the part.
     * @return True when the path names a bootloader or partition-table image,
     *         which is never written over the air.
     */
    bool isProtectedRegion(uint32_t offset, const String &path) const;

    std::vector<PartInfo> parts_;
    bool busy_ = false;
    bool needsReboot_ = false;
    bool fsUnmounted_ = false;
    String lastError_;
    String targetVersion_;
    ActivePart active_;
    const esp_partition_t *targetOtaPartition_ = nullptr;
};
