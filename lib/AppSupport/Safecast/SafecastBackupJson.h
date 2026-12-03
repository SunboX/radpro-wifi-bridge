/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <ArduinoJson.h>

#include "AppConfig/AppConfig.h"
#include "Safecast/SafecastConfig.h"
#include "Safecast/SafecastPayload.h"
#include "Safecast/SafecastProtocol.h"

namespace SafecastBackupJson
{
/**
 * Adds all Safecast settings to a backup.
 *
 * The API key is exported in plain text so a restore is complete; the
 * backup file must be treated as secret.
 *
 * @param doc Backup JSON document; keys are added or overwritten.
 * @param config Configuration to export.
 */
inline void appendConfig(JsonDocument &doc, const AppConfig &config)
{
    doc["safecastEnabled"] = config.safecastEnabled;
    doc["safecastApiBaseUrl"] = config.safecastApiBaseUrl;
    doc["safecastUseTestApi"] = config.safecastUseTestApi;
    doc["safecastCustomApiBaseUrl"] = config.safecastCustomApiBaseUrl;
    doc["safecastApiKey"] = config.safecastApiKey;
    doc["safecastDeviceId"] = config.safecastDeviceId;
    doc["safecastLatitude"] = config.safecastLatitude;
    doc["safecastLongitude"] = config.safecastLongitude;
    doc["safecastHeightCm"] = config.safecastHeightCm;
    doc["safecastLocationName"] = config.safecastLocationName;
    doc["safecastUnit"] = config.safecastUnit;
    doc["safecastUploadIntervalSeconds"] = config.safecastUploadIntervalSeconds;
    doc["safecastDebug"] = config.safecastDebug;
}

/**
 * Restores the Safecast settings from a backup.
 *
 * Only keys present in `input` are applied; non-string values for string
 * settings are ignored. Strings are trimmed and URLs lose trailing slashes.
 * An unknown unit is ignored and the upload interval is raised to at least
 * 60 s. Afterwards empty base URL and unit fall back to the defaults. Field
 * contents (coordinates, IDs, URLs) are not validated here;
 * SafecastConfig::resolve() rejects invalid values before publishing. Does
 * not persist anything; the caller saves the updated configuration.
 *
 * @param input Parsed backup JSON object.
 * @param config Configuration updated in place.
 */
inline void applyConfig(JsonVariantConst input, AppConfig &config)
{
    /**
     * Copies a trimmed string value into a setting if the key holds a string.
     *
     * @param target Setting to overwrite.
     * @param value JSON value; null and non-string values are ignored.
     * @param normalizeUrl true to strip trailing slashes from a URL.
     */
    auto setString = [](String &target, JsonVariantConst value, bool normalizeUrl = false) {
        if (value.isNull())
        {
            return;
        }

        String text;
        if (value.is<const char *>())
        {
            text = String(value.as<const char *>());
        }
        else
        {
            return;
        }

        text.trim();
        if (normalizeUrl && text.length())
        {
            text = SafecastProtocol::normalizeBaseUrl(text);
        }
        target = text;
    };

    /**
     * Copies a boolean value into a setting if the key is present.
     *
     * @param target Setting to overwrite.
     * @param value JSON value; null is ignored, other types use ArduinoJson's
     *        bool conversion.
     */
    auto setBool = [](bool &target, JsonVariantConst value) {
        if (!value.isNull())
        {
            target = value.as<bool>();
        }
    };

    if (!input["safecastEnabled"].isNull())
    {
        config.safecastEnabled = input["safecastEnabled"].as<bool>();
    }
    setString(config.safecastApiBaseUrl, input["safecastApiBaseUrl"], true);
    setBool(config.safecastUseTestApi, input["safecastUseTestApi"]);
    setString(config.safecastCustomApiBaseUrl, input["safecastCustomApiBaseUrl"], true);
    setString(config.safecastApiKey, input["safecastApiKey"]);
    setString(config.safecastDeviceId, input["safecastDeviceId"]);
    setString(config.safecastLatitude, input["safecastLatitude"]);
    setString(config.safecastLongitude, input["safecastLongitude"]);
    setString(config.safecastHeightCm, input["safecastHeightCm"]);
    setString(config.safecastLocationName, input["safecastLocationName"]);

    String unit;
    if (input["safecastUnit"].is<const char *>())
    {
        unit = SafecastPayload::normalizeUnit(String(input["safecastUnit"].as<const char *>()));
    }
    if (unit.length())
    {
        config.safecastUnit = unit;
    }

    if (!input["safecastUploadIntervalSeconds"].isNull())
    {
        uint32_t interval = input["safecastUploadIntervalSeconds"].as<uint32_t>();
        if (interval < SafecastConfig::kMinUploadIntervalSeconds)
        {
            interval = SafecastConfig::kMinUploadIntervalSeconds;
        }
        config.safecastUploadIntervalSeconds = interval;
    }

    setBool(config.safecastDebug, input["safecastDebug"]);

    if (!config.safecastApiBaseUrl.length())
    {
        config.safecastApiBaseUrl = SafecastProtocol::kProductionApiBaseUrl;
    }
    if (!config.safecastUnit.length())
    {
        config.safecastUnit = "cpm";
    }
    if (config.safecastUploadIntervalSeconds < SafecastConfig::kMinUploadIntervalSeconds)
    {
        config.safecastUploadIntervalSeconds = SafecastConfig::kMinUploadIntervalSeconds;
    }
}
} // namespace SafecastBackupJson
