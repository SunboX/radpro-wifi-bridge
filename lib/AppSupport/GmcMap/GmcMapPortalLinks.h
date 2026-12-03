/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace GmcMapPortalLinks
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
 * Builds the public GMCMap history page link for a Geiger counter.
 *
 * The ID is inserted without URL encoding; the portal HTML-escapes the
 * result before rendering it.
 *
 * @param deviceId GMCMap Geiger counter ID.
 * @return History page URL, or an empty string if the ID is blank.
 */
inline String buildGmcMapDeviceHistoryUrl(const String &deviceId)
{
    const String trimmedDeviceId = trimId(deviceId);
    if (!trimmedDeviceId.length())
    {
        return String();
    }

    return String("https://www.gmcmap.com/historyData.asp?Param_ID=") + trimmedDeviceId + "&systemTimeZone=1";
}
} // namespace GmcMapPortalLinks
