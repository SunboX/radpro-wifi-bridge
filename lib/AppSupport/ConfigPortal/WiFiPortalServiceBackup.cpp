/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "AppConfig/UsbRecoverySettings.h"
#include "ConfigPortal/PortalSecurity.h"
#include "OpenRadiation/OpenRadiationBackupJson.h"
#include "Safecast/SafecastBackupJson.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <vector>

void WiFiPortalService::sendConfigBackupPage(const String &message)
{
    if (!manager_.server)
    {
        return;
    }

    bool isError = message.startsWith(F("ERROR:"));
    String display = isError ? message.substring(6) : message;
    display.trim();

    String noticeClass;
    if (!display.length())
    {
        noticeClass = "hidden";
    }
    else
    {
        noticeClass = isError ? "error" : "success";
    }

    TemplateReplacements vars = {
        {"{{NOTICE_CLASS}}", noticeClass},
        {"{{NOTICE_TEXT}}", htmlEscape(display)}};

    appendCommonTemplateVars(vars);
    sendTemplate("/portal/backup.html", vars);
}

void WiFiPortalService::handleConfigDownload()
{
    if (!manager_.server)
    {
        return;
    }

    auto &server = *manager_.server;

    String json = exportConfigJson();
    server.sendHeader("Cache-Control", "no-cache, no-store, must-revalidate");
    server.sendHeader("Pragma", "no-cache");
    server.sendHeader("Expires", "0");
    server.sendHeader("Content-Disposition", "attachment; filename=\"radpro-wifi-bridge-config.json\"");
    server.send(200, "application/json", json);
}

void WiFiPortalService::handleConfigRestore()
{
    if (!manager_.server)
    {
        return;
    }

    auto &server = *manager_.server;
    String body;
    if (server.hasArg("configJson"))
    {
        body = server.arg("configJson");
    }
    else if (server.hasArg("plain"))
    {
        body = server.arg("plain");
    }

    body.trim();
    if (!body.length())
    {
        sendConfigBackupPage(F("ERROR: No configuration data received."));
        return;
    }

    String error;
    if (importConfigJson(body, error))
    {
        sendConfigBackupPage(F("Configuration restored. The bridge will reconnect with the imported settings."));

        // Close portal and reboot into the restored configuration for a clean start.
        if (manager_.getConfigPortalActive())
        {
            manager_.stopConfigPortal();
        }
        if (manager_.getWebPortalActive())
        {
            manager_.stopWebPortal();
        }

        onboardingMode_ = false;
        pendingReconnect_ = false;
        lastReconnectAttemptMs_ = 0;
        waitingForIpSinceMs_ = 0;
        hasLoggedIp_ = false;
        scheduleRestart("config restore");
    }
    else
    {
        sendConfigBackupPage(String(F("ERROR: ")) + error);
    }
}

String WiFiPortalService::exportConfigJson() const
{
    JsonDocument doc;
    doc["schema"] = "radpro-wifi-bridge-config";
    doc["bridgeFirmware"] = BRIDGE_FIRMWARE_VERSION;
    doc["generatedMs"] = millis();
    doc["deviceName"] = config_.deviceName;
    doc["mqttEnabled"] = config_.mqttEnabled;
    doc["mqttHost"] = config_.mqttHost;
    doc["mqttPort"] = config_.mqttPort;
    doc["mqttClient"] = config_.mqttClient;
    doc["mqttUser"] = config_.mqttUser;
    doc["mqttPassword"] = config_.mqttPassword;
    doc["mqttTopic"] = config_.mqttTopic;
    doc["mqttFullTopic"] = config_.mqttFullTopic;
    doc["readIntervalMs"] = config_.readIntervalMs;
    UsbRecoverySettings::appendConfig(doc, config_);
    doc["openSenseMapEnabled"] = config_.openSenseMapEnabled;
    doc["openSenseBoxId"] = config_.openSenseBoxId;
    doc["openSenseApiKey"] = config_.openSenseApiKey;
    doc["openSenseTubeRateSensorId"] = config_.openSenseTubeRateSensorId;
    doc["openSenseDoseRateSensorId"] = config_.openSenseDoseRateSensorId;
    doc["gmcMapEnabled"] = config_.gmcMapEnabled;
    doc["gmcMapAccountId"] = config_.gmcMapAccountId;
    doc["gmcMapDeviceId"] = config_.gmcMapDeviceId;
    doc["radmonEnabled"] = config_.radmonEnabled;
    doc["radmonUser"] = config_.radmonUser;
    doc["radmonPassword"] = config_.radmonPassword;
    doc["openRadiationEnabled"] = config_.openRadiationEnabled;
    doc["openRadiationDeviceId"] = config_.openRadiationDeviceId;
    doc["openRadiationApiKey"] = config_.openRadiationApiKey;
    doc["openRadiationLatitude"] = config_.openRadiationLatitude;
    doc["openRadiationLongitude"] = config_.openRadiationLongitude;
    doc["openRadiationAltitude"] = config_.openRadiationAltitude;
    doc["openRadiationAccuracy"] = config_.openRadiationAccuracy;
    OpenRadiationBackupJson::appendMeasurementConfig(doc, config_);
    SafecastBackupJson::appendConfig(doc, config_);

    String json;
    serializeJsonPretty(doc, json);
    return json;
}

bool WiFiPortalService::importConfigJson(const String &body, String &errorMessage)
{
    errorMessage = String();
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, body);
    if (err)
    {
        errorMessage = String(F("Invalid JSON: ")) + err.c_str();
        return false;
    }

    AppConfig updated = config_;

    /**
     * Copies a trimmed JSON string into @p target; missing or non-string values leave it unchanged.
     *
     * @param target Setting to update.
     * @param value JSON member, possibly null.
     */
    auto setString = [](String &target, JsonVariantConst value)
    {
        if (value.isNull())
        {
            return;
        }
        if (value.is<const char *>())
        {
            String s(value.as<const char *>());
            s.trim();
            target = s;
        }
        else if (value.is<String>())
        {
            String s = value.as<String>();
            s.trim();
            target = s;
        }
    };

    /**
     * Copies a JSON value converted with ArduinoJson's as<bool>() into @p target unless it is missing.
     *
     * @param target Setting to update.
     * @param value JSON member, possibly null.
     */
    auto setBool = [](bool &target, JsonVariantConst value)
    {
        if (!value.isNull())
        {
            target = value.as<bool>();
        }
    };

    /**
     * Copies a JSON number in the range 1-65535 into @p target; missing, 0, or larger values are ignored.
     *
     * @param target Setting to update (used for the TCP port).
     * @param value JSON member, possibly null.
     */
    auto setUint16 = [](uint16_t &target, JsonVariantConst value)
    {
        if (value.isNull())
        {
            return;
        }
        uint32_t temp = value.as<uint32_t>();
        if (temp == 0 || temp > 65535)
        {
            return;
        }
        target = static_cast<uint16_t>(temp);
    };

    /**
     * Copies a JSON number converted with as<uint32_t>() into @p target unless it is missing. No range
     * check; the caller enforces limits afterwards.
     *
     * @param target Setting to update.
     * @param value JSON member, possibly null.
     */
    auto setUint32 = [](uint32_t &target, JsonVariantConst value)
    {
        if (value.isNull())
        {
            return;
        }
        uint32_t temp = value.as<uint32_t>();
        target = temp;
    };

    /**
     * Copies a JSON number into @p target, clamped to [@p minValue, @p maxValue]; missing values are ignored.
     *
     * @param target Setting to update.
     * @param value JSON member, possibly null.
     * @param minValue Lower bound, inclusive.
     * @param maxValue Upper bound, inclusive.
     */
    auto setFloat = [](float &target, JsonVariantConst value, float minValue, float maxValue)
    {
        if (value.isNull())
        {
            return;
        }
        float parsed = value.as<float>();
        if (parsed < minValue)
        {
            parsed = minValue;
        }
        if (parsed > maxValue)
        {
            parsed = maxValue;
        }
        target = parsed;
    };

    setString(updated.deviceName, doc["deviceName"]);
    setBool(updated.mqttEnabled, doc["mqttEnabled"]);
    setString(updated.mqttHost, doc["mqttHost"]);
    setUint16(updated.mqttPort, doc["mqttPort"]);
    setString(updated.mqttClient, doc["mqttClient"]);
    setString(updated.mqttUser, doc["mqttUser"]);
    setString(updated.mqttPassword, doc["mqttPassword"]);
    setString(updated.mqttTopic, doc["mqttTopic"]);
    setString(updated.mqttFullTopic, doc["mqttFullTopic"]);
    setUint32(updated.readIntervalMs, doc["readIntervalMs"]);
    if (!UsbRecoverySettings::applyConfig(doc.as<JsonVariantConst>(), updated))
    {
        errorMessage = F("USB recovery timeout must be 0 (disabled) or 60–3600 seconds.");
        return false;
    }
    setBool(updated.openSenseMapEnabled, doc["openSenseMapEnabled"]);
    setString(updated.openSenseBoxId, doc["openSenseBoxId"]);
    setString(updated.openSenseApiKey, doc["openSenseApiKey"]);
    setString(updated.openSenseTubeRateSensorId, doc["openSenseTubeRateSensorId"]);
    setString(updated.openSenseDoseRateSensorId, doc["openSenseDoseRateSensorId"]);
    setBool(updated.gmcMapEnabled, doc["gmcMapEnabled"]);
    setString(updated.gmcMapAccountId, doc["gmcMapAccountId"]);
    setString(updated.gmcMapDeviceId, doc["gmcMapDeviceId"]);
    setBool(updated.radmonEnabled, doc["radmonEnabled"]);
    setString(updated.radmonUser, doc["radmonUser"]);
    setString(updated.radmonPassword, doc["radmonPassword"]);
    setBool(updated.openRadiationEnabled, doc["openRadiationEnabled"]);
    setString(updated.openRadiationDeviceId, doc["openRadiationDeviceId"]);
    setString(updated.openRadiationApiKey, doc["openRadiationApiKey"]);
    setFloat(updated.openRadiationLatitude, doc["openRadiationLatitude"], -90.0f, 90.0f);
    setFloat(updated.openRadiationLongitude, doc["openRadiationLongitude"], -180.0f, 180.0f);
    setFloat(updated.openRadiationAltitude, doc["openRadiationAltitude"], -10000.0f, 100000.0f);
    setFloat(updated.openRadiationAccuracy, doc["openRadiationAccuracy"], 0.0f, 100000.0f);
    OpenRadiationBackupJson::applyMeasurementConfig(doc.as<JsonVariantConst>(), updated);
    SafecastBackupJson::applyConfig(doc.as<JsonVariantConst>(), updated);

    if (updated.readIntervalMs < kMinReadIntervalMs)
    {
        updated.readIntervalMs = kMinReadIntervalMs;
    }

    const std::vector<String> changedFields = collectChangedConfigFields(config_, updated);
    if (!store_.save(updated))
    {
        errorMessage = F("Failed to save configuration to NVS.");
        PortalSecurity::logConfigSaveFailure(log_, "/backup/restore", currentClientIp(), changedFields);
        led_.activateFault(FaultCode::NvsWriteFailure);
        return false;
    }

    config_ = updated;
    refreshParameters();
    led_.clearFault(FaultCode::NvsWriteFailure);
    pendingReconnect_ = true;
    lastReconnectAttemptMs_ = 0;
    hasLoggedIp_ = false;
    logConfigSave("/backup/restore", changedFields);
    return true;
}
