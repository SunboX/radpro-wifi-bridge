/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>
#include <cmath>
#include <cstdlib>

namespace SafecastPayload
{
enum class BuildError
{
    None,
    MissingLatitude,
    MissingLongitude,
    MissingValue,
    InvalidValue,
    MissingCapturedAt,
    InvalidUnit,
    InvalidDeviceId,
    InvalidHeight,
};

struct Measurement
{
    bool hasLatitude = false;
    bool hasLongitude = false;
    bool hasValue = false;
    float latitude = 0.0f;
    float longitude = 0.0f;
    float value = 0.0f;
    String unit;
    String capturedAt;
    String deviceId;
    String heightCm;
    String locationName;
};

/**
 * Normalizes a Safecast measurement unit.
 *
 * The bridge supports the Safecast units `cpm` and `usv` (µSv/h).
 *
 * @param unit Unit text; trimmed and compared case-insensitively.
 * @return "cpm" or "usv", or an empty string for any other unit.
 */
inline String normalizeUnit(const String &unit)
{
    String trimmed = unit;
    trimmed.trim();
    if (trimmed.equalsIgnoreCase("cpm"))
    {
        return String("cpm");
    }
    if (trimmed.equalsIgnoreCase("usv"))
    {
        return String("usv");
    }
    return String();
}

/**
 * Checks whether a unit is supported by the bridge.
 *
 * @param unit Unit text.
 * @return true if normalizeUnit() accepts it.
 */
inline bool isSupportedUnit(const String &unit)
{
    return normalizeUnit(unit).length() > 0;
}

/**
 * Parses a complete decimal integer such as a device ID or height.
 *
 * Surrounding whitespace is ignored; a sign is accepted, any other trailing
 * text is rejected. Out-of-range values saturate as with `strtol` (errno is
 * not checked).
 *
 * @param text Text to parse.
 * @param out Receives the value on success; unchanged on failure.
 * @return true if the whole text is an integer.
 */
inline bool parseWholeNumber(const String &text, long &out)
{
    String trimmed = text;
    trimmed.trim();
    if (!trimmed.length())
    {
        return false;
    }

    char *end = nullptr;
    const long parsed = std::strtol(trimmed.c_str(), &end, 10);
    if (!end || end == trimmed.c_str() || *end != '\0')
    {
        return false;
    }
    out = parsed;
    return true;
}

/**
 * Returns the log/health message for a payload build error.
 *
 * @param error Error to describe.
 * @return Static, NUL-terminated message (never null); empty for
 *         BuildError::None.
 */
inline const char *buildErrorText(BuildError error)
{
    switch (error)
    {
    case BuildError::None:
        return "";
    case BuildError::MissingLatitude:
        return "missing latitude";
    case BuildError::MissingLongitude:
        return "missing longitude";
    case BuildError::MissingValue:
        return "missing measurement value";
    case BuildError::InvalidValue:
        return "invalid measurement value";
    case BuildError::MissingCapturedAt:
        return "missing capture timestamp";
    case BuildError::InvalidUnit:
        return "invalid Safecast unit";
    case BuildError::InvalidDeviceId:
        return "invalid Safecast device ID";
    case BuildError::InvalidHeight:
        return "invalid Safecast height";
    }
    return "unknown Safecast payload error";
}

/**
 * Builds the JSON body for Safecast `POST /measurements.json`.
 *
 * Writes the Safecast API measurement fields `latitude`, `longitude`,
 * `value`, `unit` and `captured_at`, plus the optional `device_id`,
 * `height` (cm) and `location_name`. The API key is not part of the body;
 * it travels in the query string.
 *
 * @param doc Output document; cleared after the required fields validate.
 * @param measurement Measurement to encode. `value` must be finite and
 *        non-negative, in the unit given by `unit` (CPM or µSv/h).
 * @return BuildError::None on success, otherwise the first problem found.
 *         `doc` may be partially filled when an optional field is invalid.
 */
inline BuildError buildPayloadDocument(JsonDocument &doc, const Measurement &measurement)
{
    if (!measurement.hasLatitude)
    {
        return BuildError::MissingLatitude;
    }
    if (!measurement.hasLongitude)
    {
        return BuildError::MissingLongitude;
    }
    if (!measurement.hasValue)
    {
        return BuildError::MissingValue;
    }
    if (!std::isfinite(measurement.value) || measurement.value < 0.0f)
    {
        return BuildError::InvalidValue;
    }

    const String unit = normalizeUnit(measurement.unit);
    if (!unit.length())
    {
        return BuildError::InvalidUnit;
    }

    String capturedAt = measurement.capturedAt;
    capturedAt.trim();
    if (!capturedAt.length())
    {
        return BuildError::MissingCapturedAt;
    }

    doc.clear();
    doc["latitude"] = measurement.latitude;
    doc["longitude"] = measurement.longitude;
    doc["value"] = measurement.value;
    doc["unit"] = unit;
    doc["captured_at"] = capturedAt;

    if (measurement.deviceId.length())
    {
        long deviceId = 0;
        if (!parseWholeNumber(measurement.deviceId, deviceId) || deviceId < 0)
        {
            return BuildError::InvalidDeviceId;
        }
        doc["device_id"] = deviceId;
    }

    if (measurement.heightCm.length())
    {
        long heightCm = 0;
        if (!parseWholeNumber(measurement.heightCm, heightCm) || heightCm < 0)
        {
            return BuildError::InvalidHeight;
        }
        doc["height"] = heightCm;
    }

    String locationName = measurement.locationName;
    locationName.trim();
    if (locationName.length())
    {
        doc["location_name"] = locationName;
    }

    return BuildError::None;
}
} // namespace SafecastPayload
