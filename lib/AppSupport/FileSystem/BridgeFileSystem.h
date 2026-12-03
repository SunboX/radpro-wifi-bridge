/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

/** LittleFS mount and diagnostics for the portal asset partition. */
namespace BridgeFileSystem
{
constexpr const char *kBasePath = "/littlefs";
constexpr const char *kLabel = "spiffs";
constexpr uint8_t kMaxFiles = 10;

/**
 * Mounts LittleFS on the `spiffs` partition and logs its state and contents.
 *
 * Blocks for the mount (and a format, when requested and needed) and for the
 * directory listing. Called from setup() and the OTA handlers on the loop task.
 *
 * @param log Log sink.
 * @param stage Label for the log, or null.
 * @param formatOnFail Whether to format the partition when mounting fails.
 *        Formatting erases all portal assets.
 * @return true when mounted.
 */
bool mount(Print &log, const char *stage, bool formatOnFail);

/**
 * Logs total and used bytes of the partition.
 *
 * @param log Log sink.
 * @param stage Label for the log, or null.
 */
void logStats(Print &log, const char *stage);

/**
 * Logs every file with its size, recursing into directories.
 *
 * @param log Log sink.
 * @param reason Label for the log, or null.
 */
void dumpTree(Print &log, const char *reason);

/**
 * Logs every file with its size, recursing into directories.
 *
 * @param log Log sink.
 * @param reason Label for the log in flash, or null.
 */
void dumpTree(Print &log, const __FlashStringHelper *reason);
}
