/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <cmath>

namespace GmcMapPayload
{
/**
 * Formats a count rate as a whole number for GMCMap.
 *
 * @param cpm Count rate in counts per minute.
 * @return Value rounded half up to an integer; "0" for non-finite, zero or
 *         negative input.
 */
inline String formatCpm(float cpm)
{
    if (!std::isfinite(cpm) || cpm <= 0.0f)
    {
        return "0";
    }

    return String(static_cast<long>(std::floor(cpm + 0.5f)));
}

/**
 * Builds the GMCMap upload request target
 * `/log2.asp?AID=..&GID=..&CPM=..&ACPM=..&uSV=..`.
 *
 * The IDs and dose rate are inserted without URL encoding. The result
 * contains the account and device IDs; log it only through
 * GmcMapLogRedaction::redactQueryForLogs().
 *
 * @param accountId GMCMap user account ID.
 * @param deviceId GMCMap Geiger counter ID.
 * @param cpm Latest count rate in CPM.
 * @param acpm Average count rate in CPM.
 * @param uSv Dose rate in µSv/h as text.
 * @return Request target (path and query).
 */
inline String buildLogQuery(const String &accountId,
                            const String &deviceId,
                            float cpm,
                            float acpm,
                            const String &uSv)
{
    String query = "/log2.asp?AID=";
    query += accountId;
    query += "&GID=";
    query += deviceId;
    query += "&CPM=";
    query += formatCpm(cpm);
    query += "&ACPM=";
    query += formatCpm(acpm);
    query += "&uSV=";
    query += uSv;
    return query;
}
} // namespace GmcMapPayload
