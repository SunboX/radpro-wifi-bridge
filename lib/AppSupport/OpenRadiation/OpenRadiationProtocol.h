/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace OpenRadiationProtocol
{
static constexpr const char *kSubmitHost = "submit.openradiation.net";
static constexpr const char *kRequestHost = "request.openradiation.net";
static constexpr const char *kContentType = "application/json";
static constexpr const char *kAccept = "application/json, application/vnd.api+json";

/**
 * Chooses the apparatus ID sent to OpenRadiation.
 *
 * @param configuredId Apparatus ID entered in the portal; may be empty.
 * @param deviceId Device ID reported by the detector.
 * @return The trimmed configured ID, or the trimmed detector ID if none is
 *         configured; empty if both are blank.
 */
inline String resolveApparatusId(const String &configuredId, const String &deviceId)
{
    String apparatusId = configuredId;
    apparatusId.trim();
    if (apparatusId.length())
    {
        return apparatusId;
    }

    apparatusId = deviceId;
    apparatusId.trim();
    return apparatusId;
}

/**
 * Builds the request API path that looks up one published measurement.
 *
 * The OpenRadiation request API takes the API key as a query parameter, so
 * the returned path contains the key and must not be logged unredacted.
 * Inputs are inserted without URL encoding.
 *
 * @param reportUuid Report UUID of the measurement.
 * @param apiKey OpenRadiation API key.
 * @return Path for request.openradiation.net, or an empty string if either
 *         input is blank.
 */
inline String buildMeasurementLookupPath(const String &reportUuid, const String &apiKey)
{
    String trimmedReportUuid = reportUuid;
    String trimmedApiKey = apiKey;
    trimmedReportUuid.trim();
    trimmedApiKey.trim();

    if (!trimmedReportUuid.length() || !trimmedApiKey.length())
    {
        return String();
    }

    return String("/measurements/") + trimmedReportUuid +
           "?apiKey=" + trimmedApiKey +
           "&response=complete&withEnclosedObject=no";
}

/**
 * Builds the `organisationReporting` value that identifies this software.
 *
 * @param bridgeVersion Firmware version, or empty.
 * @return "radpro-wifi-bridge_<version>", or "radpro-wifi-bridge" without a
 *         version.
 */
inline String buildOrganisationReporting(const String &bridgeVersion)
{
    String value = "radpro-wifi-bridge";
    if (!bridgeVersion.length())
    {
        return value;
    }

    value += "_";
    value += bridgeVersion;
    return value;
}
} // namespace OpenRadiationProtocol
