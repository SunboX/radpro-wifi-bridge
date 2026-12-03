/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace GmcMapLogRedaction
{
static constexpr const char *kRedactedSecret = "***REDACTED***";

/**
 * Replaces the value of one query parameter with a placeholder.
 *
 * Only the first occurrence (after `?` or `&`) is redacted; the parameter
 * name is matched case-sensitively.
 *
 * @param query Request target with a query string.
 * @param paramName Parameter name without `=`; null or empty returns the
 *        input unchanged.
 * @return Copy of `query` with the value replaced by `***REDACTED***`, or
 *         the unchanged input if the parameter is absent.
 */
inline String redactParam(const String &query, const char *paramName)
{
    if (!paramName || !paramName[0])
    {
        return query;
    }

    String markerQuestion = String("?") + paramName + "=";
    String markerAmp = String("&") + paramName + "=";

    int markerStart = query.indexOf(markerQuestion);
    size_t markerLength = markerQuestion.length();
    if (markerStart < 0)
    {
        markerStart = query.indexOf(markerAmp);
        markerLength = markerAmp.length();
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

/**
 * Redacts the GMCMap account ID (`AID`) and Geiger counter ID (`GID`) from a
 * log2.asp request target; the bridge treats both as credentials because
 * they are all GMCMap needs to accept an upload.
 *
 * @param query Request target from GmcMapPayload::buildLogQuery().
 * @return Copy safe for logging.
 */
inline String redactQueryForLogs(const String &query)
{
    String redacted = redactParam(query, "AID");
    redacted = redactParam(redacted, "GID");
    return redacted;
}
} // namespace GmcMapLogRedaction
