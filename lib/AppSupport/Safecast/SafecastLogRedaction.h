/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace SafecastLogRedaction
{
static constexpr const char *kRedactedSecret = "***REDACTED***";

/**
 * Replaces the value of one query parameter with a placeholder.
 *
 * Only the first occurrence (after `?` or `&`) is redacted.
 *
 * @param url URL or path with a query string.
 * @param paramName Parameter name without `=`; null or empty returns the
 *        input unchanged.
 * @return Copy of `url` with the value replaced by `***REDACTED***`, or the
 *         unchanged input if the parameter is absent.
 */
inline String redactParam(const String &url, const char *paramName)
{
    if (!paramName || !paramName[0])
    {
        return url;
    }

    String markerQuestion = String("?") + paramName + "=";
    String markerAmp = String("&") + paramName + "=";

    int markerStart = url.indexOf(markerQuestion);
    size_t markerLength = markerQuestion.length();
    if (markerStart < 0)
    {
        markerStart = url.indexOf(markerAmp);
        markerLength = markerAmp.length();
        if (markerStart < 0)
        {
            return url;
        }
    }

    const size_t valueStart = static_cast<size_t>(markerStart) + markerLength;
    int nextParam = url.indexOf('&', valueStart);
    const size_t valueEnd = nextParam >= 0 ? static_cast<size_t>(nextParam) : url.length();

    String redacted = url.substring(0, valueStart);
    redacted += kRedactedSecret;
    redacted += url.substring(valueEnd);
    return redacted;
}

/**
 * Redacts the Safecast `api_key` query parameter for logs and the portal.
 *
 * @param url Measurement URL built by SafecastProtocol.
 * @return URL with the API key replaced by a placeholder.
 */
inline String redactUrlForLogs(const String &url)
{
    return redactParam(url, "api_key");
}

/**
 * Masks a secret for display as a form placeholder.
 *
 * Keeps the first and last four characters of secrets with at least 8
 * characters and replaces the rest with at least 8 asterisks, so short keys
 * do not reveal their length.
 *
 * @param secret Secret to mask.
 * @return Empty for an empty secret, "Configured" for fewer than 8
 *         characters, otherwise the masked form.
 */
inline String maskSecretForDisplay(const String &secret)
{
    if (!secret.length())
    {
        return String();
    }
    if (secret.length() < 8)
    {
        return String("Configured");
    }

    String masked = secret.substring(0, 4);
    const size_t starCount = secret.length() > 16 ? secret.length() - 8 : 8;
    for (size_t i = 0; i < starCount; ++i)
    {
        masked += '*';
    }
    masked += secret.substring(secret.length() - 4);
    return masked;
}
} // namespace SafecastLogRedaction
