/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace OpenSenseMapPortalLinks
{
/**
 * Returns a copy of an ID with leading and trailing whitespace removed.
 *
 * @param value ID entered in the portal.
 * @return Trimmed copy.
 */
inline String trimId(const String &value)
{
    String trimmed = value;
    trimmed.trim();
    return trimmed;
}

/**
 * Builds the public openSenseMap explorer link for a senseBox.
 *
 * The ID is inserted as-is (after trimming); the portal HTML-escapes the
 * result before rendering it.
 *
 * @param boxId senseBox ID from the configuration.
 * @return `https://opensensemap.org/explore/<boxId>`, or an empty string if
 *         the ID is blank.
 */
inline String buildOpenSenseMapBoxUrl(const String &boxId)
{
    const String trimmedBoxId = trimId(boxId);
    if (!trimmedBoxId.length())
    {
        return String();
    }

    return String("https://opensensemap.org/explore/") + trimmedBoxId;
}

/**
 * Builds the openSenseMap account link for editing a box's sensors.
 *
 * The sensor ID only decides whether the link is shown; the URL itself points
 * to the box's sensor list.
 *
 * @param boxId senseBox ID from the configuration.
 * @param sensorId Sensor ID the link is shown for.
 * @return `https://opensensemap.org/account/<boxId>/edit/sensors`, or an
 *         empty string if either ID is blank.
 */
inline String buildOpenSenseMapSensorSettingsUrl(const String &boxId, const String &sensorId)
{
    const String trimmedBoxId = trimId(boxId);
    const String trimmedSensorId = trimId(sensorId);

    if (!trimmedBoxId.length() || !trimmedSensorId.length())
    {
        return String();
    }

    return String("https://opensensemap.org/account/") + trimmedBoxId + "/edit/sensors";
}
} // namespace OpenSenseMapPortalLinks
