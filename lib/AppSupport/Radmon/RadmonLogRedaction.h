/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace RadmonLogRedaction
{
static constexpr const char *kRedactedSecret = "***REDACTED***";

/**
 * Redacts the `password` parameter from a Radmon submit request target.
 *
 * Only the first occurrence (after `?` or `&`) is redacted.
 *
 * @param query Request target with a query string.
 * @return Copy with the password value replaced by `***REDACTED***`, or the
 *         unchanged input if there is no password parameter.
 */
inline String redactQueryForLogs(const String &query)
{
    int markerStart = query.indexOf("?password=");
    // strlen("?password=") == strlen("&password=") == 10
    size_t markerLength = 10;
    if (markerStart < 0)
    {
        markerStart = query.indexOf("&password=");
        if (markerStart < 0)
        {
            return query;
        }
    }

    const size_t valueStart = static_cast<size_t>(markerStart) + markerLength;
    int nextParam = query.indexOf('&', valueStart);
    const size_t valueEnd = nextParam >= 0 ? static_cast<size_t>(nextParam) : query.length();

    String redacted = query.substring(0, valueStart);
    redacted += kRedactedSecret;
    redacted += query.substring(valueEnd);
    return redacted;
}
} // namespace RadmonLogRedaction
