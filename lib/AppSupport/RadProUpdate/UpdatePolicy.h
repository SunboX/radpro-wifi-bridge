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
/**
 * Checks that the running firmware is a stable Rad Pro release the update path
 * supports: exactly `Rad Pro <major>.<minor>.<patch>` with major 3 and at
 * least 3.0.2.
 *
 * @param firmware Firmware string from the detector identity; must not be null.
 * @return False for test builds, suffixes, unknown formats and other major versions.
 */
inline bool supportsFirmware(const char *firmware)
{
    // Conservative floor: the release explicitly documents 3.0.2+ for Bosean.
    // Reject test builds, unknown firmware and future incompatible major versions.
    unsigned major = 0, minor = 0, patch = 0;
    int consumed = 0;
    if (std::sscanf(firmware, "Rad Pro %u.%u.%u%n", &major, &minor, &patch, &consumed) != 3 ||
        firmware[consumed] != '\0')
    {
        return false;
    }
    return major == 3 && (minor > 0 || patch >= 2);
}
/** Pinned firmware image from the upstream installer. */
struct FirmwareImage
{
    const char *environment; ///< Build environment; matches Model::environment.
    const char *locale;      ///< Firmware language code.
    size_t size;             ///< Exact image size (bytes).
    const char *sha256;      ///< Lower-case hex SHA-256 of the image.
};
}
