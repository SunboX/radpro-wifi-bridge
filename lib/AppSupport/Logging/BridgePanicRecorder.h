/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <Arduino.h>

/**
 * Keeps the text of the last ESP-IDF panic across the reset and stores it in
 * NVS for `/diagnostics/crash.json`.
 *
 * The patched IDF panic printer feeds every character to
 * radpro_panic_capture_char(), which appends it to an RTC no-init buffer that
 * survives a software reset but not a power loss.
 */
namespace BridgePanicRecorder
{
/**
 * Saves a panic captured before this reset and arms capture for this boot.
 *
 * Call once early in setup(). Picks a random boot ID. When the retained
 * buffer holds a valid panic, writes it to the NVS namespace `panic-record`
 * (replacing the previous record). If that write fails, capture stays
 * disarmed so the evidence survives for the next boot.
 *
 * @param log Log sink for the result.
 */
void begin(Print &log);

/**
 * Returns the random ID chosen for this boot by begin().
 *
 * @return Boot ID, or 0 before begin().
 */
uint32_t currentBootId();

/**
 * Builds the `/diagnostics/crash.json` body from the stored panic record.
 *
 * Reads NVS. Called from the portal HTTP handler on the loop task.
 *
 * @return Serialized JSON object; `available` tells whether a record exists.
 */
String json();
}
