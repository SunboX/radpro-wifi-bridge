/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdio>

/** Readable form of the chip revision (covered by chip_revision_test.cpp). */
namespace ChipRevision
{
constexpr size_t kTextSize = 8; ///< Buffer size for the longest result, "655.35", and its terminator.

/**
 * Formats a revision as "major.minor", the form used in Espressif's data sheets.
 *
 * @param revision ESP.getChipRevision() of Arduino-ESP32 3.x: wafer major version times 100 plus wafer minor
 *     version (ESP-IDF 5.5.5, esp_chip_info_t::revision). Arduino-ESP32 2.x returned the major version only.
 * @param out Receives the terminated text.
 */
inline void format(uint16_t revision, char (&out)[kTextSize])
{
    snprintf(out, sizeof(out), "%u.%u", revision / 100U, revision % 100U);
}
} // namespace ChipRevision
