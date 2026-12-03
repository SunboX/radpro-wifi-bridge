/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include <cerrno>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <limits>

#include "AppConfig/AppConfig.h"

namespace OpenRadiationMeasurementMetadata
{
/**
 * Checks a value against the OpenRadiation `measurementEnvironment` enum.
 *
 * @param value Candidate value; compared case-sensitively.
 * @return true for "countryside", "city", "ontheroad", "inside" or "plane".
 */
inline bool isValidMeasurementEnvironment(const String &value)
{
    const char *raw = value.c_str();
    return raw &&
           (std::strcmp(raw, "countryside") == 0 ||
            std::strcmp(raw, "city") == 0 ||
            std::strcmp(raw, "ontheroad") == 0 ||
            std::strcmp(raw, "inside") == 0 ||
            std::strcmp(raw, "plane") == 0);
}

/**
 * Clamps the measurement height above ground to the accepted range.
 *
 * @param value Height in meters.
 * @return Height limited to 0-100 m. NaN is returned unchanged.
 */
inline float clampMeasurementHeight(float value)
{
    if (value < 0.0f)
    {
        return 0.0f;
    }
    if (value > 100.0f)
    {
        return 100.0f;
    }
    return value;
}

/**
 * Parses a detector tube pulse count.
 *
 * Accepts only a non-empty string of decimal digits (no sign, whitespace or
 * suffix) whose value fits into 32 bits.
 *
 * @param value Pulse count text as reported by the detector.
 * @param out Receives the count on success; unchanged on failure.
 * @return true if the text is a valid 32-bit pulse count.
 */
inline bool tryParsePulseCount(const String &value, uint32_t &out)
{
    const char *raw = value.c_str();
    if (!raw || !*raw)
    {
        return false;
    }
    if (*raw == '+' || *raw == '-')
    {
        return false;
    }
    for (const char *cursor = raw; *cursor; ++cursor)
    {
        if (!std::isdigit(static_cast<unsigned char>(*cursor)))
        {
            return false;
        }
    }

    errno = 0;
    char *end = nullptr;
    const unsigned long long parsed = std::strtoull(raw, &end, 10);
    if (errno == ERANGE || !end || *end != '\0')
    {
        return false;
    }
    if (parsed > std::numeric_limits<uint32_t>::max())
    {
        return false;
    }

    out = static_cast<uint32_t>(parsed);
    return true;
}

/**
 * Computes the OpenRadiation `hitsNumber` (pulses counted in the window).
 *
 * A smaller end count (detector reset or counter wrap) is rejected instead
 * of guessing, so the optional field is omitted.
 *
 * @param startValue Pulse count at the window start.
 * @param endValue Pulse count at the window end.
 * @param out Receives `end - start` on success; unchanged on failure.
 * @return true if both counts parse and the end is not below the start.
 */
inline bool tryComputeHitsNumber(const String &startValue, const String &endValue, uint32_t &out)
{
    uint32_t startPulseCount = 0;
    uint32_t endPulseCount = 0;
    if (!tryParsePulseCount(startValue, startPulseCount))
    {
        return false;
    }
    if (!tryParsePulseCount(endValue, endPulseCount))
    {
        return false;
    }
    if (endPulseCount < startPulseCount)
    {
        return false;
    }
    out = endPulseCount - startPulseCount;
    return true;
}

/**
 * Adds the optional OpenRadiation measurement fields that have valid values.
 *
 * Adds `measurementEnvironment`, `measurementHeight` (m), `altitudeAccuracy`
 * (m, from the configured accuracy), `endTime` (ISO 8601 UTC) and
 * `hitsNumber`. Each field is omitted when its source is unset or invalid.
 *
 * @param data The `data` object of the submit payload; modified in place.
 * @param config Configuration with the measurement metadata.
 * @param endTime Window end timestamp, or empty.
 * @param startPulseCount Pulse count at the window start, or empty.
 * @param endPulseCount Pulse count at the window end, or empty.
 */
inline void appendOptionalFields(JsonObject data,
                                 const AppConfig &config,
                                 const String &endTime,
                                 const String &startPulseCount,
                                 const String &endPulseCount)
{
    if (config.openRadiationMeasurementEnvironment.length() &&
        isValidMeasurementEnvironment(config.openRadiationMeasurementEnvironment))
    {
        data["measurementEnvironment"] = config.openRadiationMeasurementEnvironment;
    }

    if (config.openRadiationMeasurementHeight > 0.0f)
    {
        data["measurementHeight"] = clampMeasurementHeight(config.openRadiationMeasurementHeight);
    }

    if (config.openRadiationAccuracy > 0.0f)
    {
        data["altitudeAccuracy"] = config.openRadiationAccuracy;
    }

    if (endTime.length())
    {
        data["endTime"] = endTime;
    }

    uint32_t hitsNumber = 0;
    if (tryComputeHitsNumber(startPulseCount, endPulseCount, hitsNumber))
    {
        data["hitsNumber"] = hitsNumber;
    }
}
} // namespace OpenRadiationMeasurementMetadata
