// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace RadProUpdate
{
/** Detector model that the bridge may flash. */
struct Model
{
    const char *name;        ///< Model name exactly as reported in the `GET deviceId` reply.
    const char *environment; ///< Upstream installer build environment.
    uint16_t productId;      ///< Expected STM32 product ID from bootloader Get ID.
    uint32_t flashSize;      ///< Total MCU flash size (bytes); the last page holds settings.
    bool extendedErase;      ///< True: STM32 Extended Erase and Go; false: GQ legacy erase and reset via control lines.
};
/** Supported models; the update is refused for any other detector. */
static constexpr Model models[] = {
    {"Bosean FS-600", "bosean-fs600", 0x460, 0x20000, true},
    {"Bosean FS-1000", "bosean-fs1000", 0x460, 0x20000, true},
    {"Bosean FS-5000", "bosean-fs5000", 0x435, 0x40000, true},
    {"GQ GMC-800", "gq-gmc800", 0x414, 0x40000, false},
};
/**
 * @param name Model name from the detector identity; must not be null.
 * @return Matching supported model (exact, case-sensitive), or null.
 */
inline const Model *findModel(const char *name)
{
    for (const auto &model : models)
    {
        if (std::strcmp(name, model.name) == 0)
        {
            return &model;
        }
    }
    return nullptr;
}
/** Stable Rad Pro release number; upstream omits a zero patch level ("3.2" is 3.2.0). */
struct Version
{
    unsigned major; ///< Major release, 0..999.
    unsigned minor; ///< Minor release, 0..999.
    unsigned patch; ///< Patch level, 0..999; 0 when the text has only two components.
};

/**
 * Parses a stable release number as upstream tags and reports it: `<major>.<minor>`
 * or `<major>.<minor>.<patch>`, each component 1..3 decimal digits, nothing else
 * (no sign, space or suffix such as "beta1" or "test17").
 *
 * @param text    Release text; must not be null.
 * @param version Receives the release; unchanged on failure.
 * @return False for any other text.
 */
inline bool parseVersion(const char *text, Version &version)
{
    unsigned parts[3] = {0, 0, 0};
    size_t count = 0;
    const char *cursor = text;
    while (count < 3)
    {
        size_t digits = 0;
        unsigned value = 0;
        // At most 4 digits are consumed so a 4th one is detected without overflowing value.
        while (*cursor >= '0' && *cursor <= '9' && digits < 4)
        {
            value = value * 10 + static_cast<unsigned>(*cursor - '0');
            ++cursor;
            ++digits;
        }
        if (digits == 0 || digits > 3)
        {
            return false;
        }
        parts[count++] = value;
        if (*cursor != '.')
        {
            break;
        }
        ++cursor;
    }
    if (*cursor != '\0' || count < 2)
    {
        return false;
    }
    version = {parts[0], parts[1], parts[2]};
    return true;
}

/**
 * Parses the firmware field of the `GET deviceId` reply, which Rad Pro builds as
 * FIRMWARE_NAME " " FIRMWARE_VERSION (radpro platform.io/src/system/system.h).
 *
 * @param firmware Firmware string such as "Rad Pro 3.1.1"; must not be null.
 * @param version  Receives the release; unchanged on failure.
 * @return False unless the text is exactly "Rad Pro " followed by a stable release number.
 */
inline bool parseFirmwareVersion(const char *firmware, Version &version)
{
    constexpr const char *kPrefix = "Rad Pro ";
    const size_t prefixLength = std::strlen(kPrefix);
    return std::strncmp(firmware, kPrefix, prefixLength) == 0 && parseVersion(firmware + prefixLength, version);
}

/**
 * @param a First release.
 * @param b Second release.
 * @return Negative if @p a is older than @p b, 0 if equal, positive if newer.
 */
inline int compareVersions(const Version &a, const Version &b)
{
    if (a.major != b.major)
    {
        return a.major < b.major ? -1 : 1;
    }
    if (a.minor != b.minor)
    {
        return a.minor < b.minor ? -1 : 1;
    }
    if (a.patch != b.patch)
    {
        return a.patch < b.patch ? -1 : 1;
    }
    return 0;
}

/**
 * Checks that the running firmware is a stable Rad Pro release the update path
 * supports when installing @p targetVersion: major 3, at least 3.0.2, and not
 * newer than the target.
 *
 * @param firmware      Firmware string from the detector identity; must not be null.
 * @param targetVersion Release the bridge would install (RadProUpdate::kVersion); must not be null.
 * @return False for test builds, suffixes, unknown formats, other major versions,
 *         and detectors that already run a newer release than the target.
 */
inline bool supportsFirmware(const char *firmware, const char *targetVersion)
{
    Version installed{};
    Version target{};
    if (!parseFirmwareVersion(firmware, installed) || !parseVersion(targetVersion, target))
    {
        return false;
    }
    // Conservative floor: the release explicitly documents 3.0.2+ for Bosean (upstream installer
    // refuses "<= 3.0.1"). Same major only: a future major release may change the bootloader entry
    // command or flash layout. No downgrade: an older release cannot be assumed to understand
    // settings and data log pages that a newer one wrote.
    constexpr Version kMinimum{3, 0, 2};
    return installed.major == 3 && target.major == 3 && compareVersions(installed, kMinimum) >= 0 &&
           compareVersions(installed, target) <= 0;
}
/** Pinned firmware image from the upstream installer. */
struct FirmwareImage
{
    const char *environment; ///< Build environment; matches Model::environment.
    const char *locale;      ///< Firmware language code.
    size_t size;             ///< Exact image size (bytes).
    const char *sha256;      ///< Lower-case hex SHA-256 of the image.
};
/** Buffer size that fits every message formatStagingWriteError() produces. */
static constexpr size_t kStagingWriteErrorSize = 192;
/**
 * Formats the message for a failed write to the LittleFS staging file, with the
 * facts needed to find the cause without a serial console: how far the upload
 * got, the errno reported by the VFS write, and the filesystem space at the time
 * of the failure.
 *
 * @param out          Destination buffer; must not be null. Always NUL-terminated when @p size > 0.
 * @param size         Size of @p out in bytes; kStagingWriteErrorSize fits every message.
 * @param offset       Bytes already staged before the failing chunk.
 * @param imageSize    Expected image size (bytes).
 * @param errorNumber  errno captured right after the failed write; 0 when the write reported none.
 * @param errorText    Description of @p errorNumber (strerror()); may be null, ignored when @p errorNumber is 0.
 * @param freeBytes    Free LittleFS bytes measured after the failure.
 * @param totalBytes   Total LittleFS bytes.
 * @return False when the message had to be truncated to fit @p size.
 */
inline bool formatStagingWriteError(char *out, size_t size, size_t offset, size_t imageSize, int errorNumber,
                                    const char *errorText, size_t freeBytes, size_t totalBytes)
{
    char cause[64];
    if (errorNumber)
    {
        snprintf(cause, sizeof(cause), "errno %d: %.40s", errorNumber, errorText ? errorText : "");
    }
    else
    {
        snprintf(cause, sizeof(cause), "no errno");
    }
    const int length = snprintf(out, size, "Staging write failed at byte %u of %u (%s; LittleFS %u of %u bytes free).",
                                static_cast<unsigned>(offset), static_cast<unsigned>(imageSize), cause,
                                static_cast<unsigned>(freeBytes), static_cast<unsigned>(totalBytes));
    return length >= 0 && static_cast<size_t>(length) < size;
}
/**
 * Decides whether a failed update has to release the detector.
 *
 * After a failure behind `START bootloader` the bridge keeps USB reserved so the
 * staged image can be retried. That retry is bound to the USB connection of the
 * upload. Once the detector is unplugged or enumerated again, no retry can ever
 * succeed, and holding on would block telemetry, settings and bridge updates
 * until the bridge loses power.
 *
 * @param busy             True while the update worker runs or was not reaped yet.
 * @param recoveryRequired True after a failure that may have left the detector in its bootloader.
 * @param sameConnection   True while the USB connection of the upload still exists.
 * @return True when the retry session is over and USB must be handed back.
 */
constexpr bool recoverySessionEnded(bool busy, bool recoveryRequired, bool sameConnection)
{
    return recoveryRequired && !busy && !sameConnection;
}
/** Buffer size that fits every message formatHandshakeError() produces with a full SerialTrace. */
static constexpr size_t kHandshakeErrorSize = 320;
/**
 * Formats the message for a bootloader handshake that failed before any erase:
 * which AN3155 step did not complete, the bytes exchanged (SerialTrace text)
 * and the USB serial adapter, so the cause can be told apart (no reply at all,
 * NACK, wrong product ID, garbled bytes from a line-coding mismatch).
 *
 * @param out            Destination buffer; must not be null. Always NUL-terminated when @p size > 0.
 * @param size           Size of @p out in bytes; kHandshakeErrorSize fits every message.
 * @param synced         False when the sync byte (0x7F) got no ACK/NACK; true when Get ID failed afterwards.
 * @param productId      Expected STM32 product ID (Model::productId).
 * @param trace          SerialTrace::text() of the handshake; may be null or empty.
 * @param vid            USB vendor ID of the adapter; 0 when unknown.
 * @param pid            USB product ID of the adapter; 0 when unknown.
 * @param adapterVersion Chip version reported by a CH34x adapter (vendor request 0x5F); 0 when unknown.
 * @return False when the message had to be truncated to fit @p size.
 */
inline bool formatHandshakeError(char *out, size_t size, bool synced, uint16_t productId, const char *trace, uint16_t vid,
                                 uint16_t pid, uint8_t adapterVersion)
{
    char step[64];
    if (synced)
    {
        snprintf(step, sizeof(step), "did not report chip ID 0x%03x", static_cast<unsigned>(productId));
    }
    else
    {
        snprintf(step, sizeof(step), "did not answer the sync byte (57600 baud, 8E1)");
    }
    char version[16];
    if (adapterVersion)
    {
        snprintf(version, sizeof(version), "0x%02x", static_cast<unsigned>(adapterVersion));
    }
    else
    {
        snprintf(version, sizeof(version), "unknown");
    }
    const int length = snprintf(out, size, "Bootloader %s. No erase was issued. Serial: %s; USB adapter %04x:%04x version %s.", step,
                                trace && *trace ? trace : "none", static_cast<unsigned>(vid), static_cast<unsigned>(pid), version);
    return length >= 0 && static_cast<size_t>(length) < size;
}
}
