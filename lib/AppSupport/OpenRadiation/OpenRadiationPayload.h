/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <ArduinoJson.h>

#include "AppConfig/AppConfig.h"
#include "OpenRadiation/OpenRadiationMeasurementMetadata.h"

namespace OpenRadiationPayload
{
static constexpr const char *kRedactedSecret = "***REDACTED***";

enum class BuildError
{
    None,
    MissingApparatusId,
    MissingApiKey,
    MissingUserId,
    MissingUserPassword,
    MissingStartTime,
};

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
    case BuildError::MissingApparatusId:
        return "missing required OpenRadiation apparatus ID";
    case BuildError::MissingApiKey:
        return "missing required OpenRadiation credentials: API key";
    case BuildError::MissingUserId:
        return "missing required OpenRadiation credentials: user ID";
    case BuildError::MissingUserPassword:
        return "missing required OpenRadiation credentials: user password";
    case BuildError::MissingStartTime:
        return "missing required OpenRadiation startTime";
    }
    return "unknown OpenRadiation payload error";
}

/**
 * Lists the OpenRadiation credentials that are not configured.
 *
 * The submit API requires the API key, and `userPwd` whenever `userId` is
 * sent; the bridge always sends both. The message names only the missing
 * fields, never their values.
 *
 * @param config Configuration to check.
 * @return Message such as "missing required OpenRadiation credentials:
 *         API key, user ID", or an empty string if all are set.
 */
inline String buildRequiredCredentialError(const AppConfig &config)
{
    String missing;

    /**
     * Appends one missing-field label to the comma-separated list.
     *
     * @param label Field name; must not be null.
     */
    auto appendMissing = [&missing](const char *label) {
        if (missing.length())
        {
            missing += ", ";
        }
        missing += label;
    };

    if (!config.openRadiationApiKey.length())
    {
        appendMissing("API key");
    }
    if (!config.openRadiationUserId.length())
    {
        appendMissing("user ID");
    }
    if (!config.openRadiationUserPassword.length())
    {
        appendMissing("user password");
    }

    if (!missing.length())
    {
        return String();
    }

    return String("missing required OpenRadiation credentials: ") + missing;
}

/**
 * Builds the JSON body for `POST /measurements` on submit.openradiation.net.
 *
 * Produces `{"apiKey": ..., "data": {...}}` with the required measurement
 * fields of the OpenRadiation submit API (`reportUuid`, `apparatusId`,
 * `value` in µSv/h, `startTime`, `latitude`, `longitude`,
 * `apparatusSensorType`, `manualReporting`, `organisationReporting`,
 * `reportContext`, `userId`, `userPwd`) plus optional fields. Altitude is
 * rounded to whole meters and omitted when 0. The document contains the API
 * key and password in clear text; call redactSecrets() before logging it.
 *
 * @param doc Output document; cleared only after validation passes.
 * @param config Configuration with credentials and location.
 * @param apparatusId Apparatus ID; required.
 * @param apparatusVersion Detector firmware version; omitted when empty.
 * @param organisationReporting Software identifier, see
 *        OpenRadiationProtocol::buildOrganisationReporting().
 * @param reportUuid Random v4 UUID identifying this report.
 * @param doseRate Dose rate in µSv/h.
 * @param startTime Window start as ISO 8601 UTC; required.
 * @param endTime Window end as ISO 8601 UTC, or empty.
 * @param startPulseCount Pulse count at the window start, or empty.
 * @param endPulseCount Pulse count at the window end, or empty.
 * @return BuildError::None on success, otherwise the first missing required
 *         input; `doc` is left unchanged on error.
 */
inline BuildError buildPayloadDocument(JsonDocument &doc,
                                       const AppConfig &config,
                                       const String &apparatusId,
                                       const String &apparatusVersion,
                                       const String &organisationReporting,
                                       const String &reportUuid,
                                       float doseRate,
                                       const String &startTime,
                                       const String &endTime,
                                       const String &startPulseCount,
                                       const String &endPulseCount)
{
    if (!apparatusId.length())
    {
        return BuildError::MissingApparatusId;
    }
    if (!config.openRadiationApiKey.length())
    {
        return BuildError::MissingApiKey;
    }
    if (!config.openRadiationUserId.length())
    {
        return BuildError::MissingUserId;
    }
    if (!config.openRadiationUserPassword.length())
    {
        return BuildError::MissingUserPassword;
    }
    if (!startTime.length())
    {
        return BuildError::MissingStartTime;
    }

    doc.clear();
    doc["apiKey"] = config.openRadiationApiKey;

    JsonObject data = doc["data"].to<JsonObject>();
    data["reportUuid"] = reportUuid;
    data["apparatusId"] = apparatusId;
    data["value"] = doseRate;
    data["startTime"] = startTime;
    data["latitude"] = config.openRadiationLatitude;
    data["longitude"] = config.openRadiationLongitude;
    if (config.openRadiationAltitude != 0.0f)
    {
        data["altitude"] = lroundf(config.openRadiationAltitude);
    }
    if (config.openRadiationAccuracy > 0.0f)
    {
        data["accuracy"] = config.openRadiationAccuracy;
    }
    if (apparatusVersion.length())
    {
        data["apparatusVersion"] = apparatusVersion;
    }
    data["apparatusSensorType"] = "geiger";
    data["manualReporting"] = false;
    data["organisationReporting"] = organisationReporting;
    data["reportContext"] = "routine";
    data["userId"] = config.openRadiationUserId;
    data["userPwd"] = config.openRadiationUserPassword;

    OpenRadiationMeasurementMetadata::appendOptionalFields(
        data,
        config,
        endTime,
        startPulseCount,
        endPulseCount);

    return BuildError::None;
}

/**
 * Replaces the API key and user password in a payload with a placeholder.
 *
 * Used for the portal dry-run preview so secrets never leave the device.
 *
 * @param doc Payload from buildPayloadDocument(); modified in place.
 */
inline void redactSecrets(JsonDocument &doc)
{
    if (!doc["apiKey"].isNull())
    {
        doc["apiKey"] = kRedactedSecret;
    }

    JsonVariant data = doc["data"];
    if (!data.isNull() && !data["userPwd"].isNull())
    {
        data["userPwd"] = kRedactedSecret;
    }
}
} // namespace OpenRadiationPayload
