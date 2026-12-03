// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>
#include "AppConfig.h"

/** Validation and backup (de)serialization of the USB recovery watchdog timeout. */
namespace UsbRecoverySettings
{
/**
 * @param seconds Timeout to check (s).
 * @return True for 0 (disabled) or kMinUsbRecoveryTimeoutSeconds..kMaxUsbRecoveryTimeoutSeconds.
 */
inline bool isValidTimeout(uint32_t seconds)
{
    return seconds == 0 || (seconds >= kMinUsbRecoveryTimeoutSeconds && seconds <= kMaxUsbRecoveryTimeoutSeconds);
}

/**
 * Parses a portal minutes field.
 *
 * @param text    Decimal minutes; surrounding whitespace is ignored.
 * @param seconds Receives minutes * 60 on success; unchanged on failure.
 * @return False for empty, non-digit, zero or values above
 *         kMaxUsbRecoveryTimeoutSeconds / 60 minutes.
 */
inline bool parseMinutes(String text, uint32_t &seconds)
{
    text.trim();
    if (!text.length())
    {
        return false;
    }
    uint32_t minutes = 0;
    for (size_t i = 0; i < text.length(); ++i)
    {
        if (text[i] < '0' || text[i] > '9')
        {
            return false;
        }
        // Checked after every digit, so the accumulator cannot overflow.
        minutes = minutes * 10 + static_cast<uint32_t>(text[i] - '0');
        if (minutes > kMaxUsbRecoveryTimeoutSeconds / 60)
        {
            return false;
        }
    }
    if (!minutes)
    {
        return false;
    }
    seconds = minutes * 60;
    return true;
}

/**
 * Adds the timeout to a configuration backup.
 *
 * @param doc    Backup document to extend.
 * @param config Source configuration.
 */
inline void appendConfig(JsonDocument &doc, const AppConfig &config)
{
    doc["usbRecoveryTimeoutSeconds"] = config.usbRecoveryTimeoutSeconds;
}

/**
 * Applies the timeout from an imported backup. Does not persist.
 *
 * @param input  Backup JSON object.
 * @param config Configuration to update.
 * @return True if the field is absent (value kept) or valid (value applied);
 *         false for a wrong type or out-of-range value.
 */
inline bool applyConfig(JsonVariantConst input, AppConfig &config)
{
    const JsonVariantConst value = input["usbRecoveryTimeoutSeconds"];
    if (value.isNull())
    {
        return true; // Older backups keep the current watchdog setting.
    }
    if (!value.is<uint32_t>() || !isValidTimeout(value.as<uint32_t>()))
    {
        return false;
    }
    config.usbRecoveryTimeoutSeconds = value.as<uint32_t>();
    return true;
}
}
