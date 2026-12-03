/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "ConfigPortal/PortalSecurity.h"
#include "RadProUpdate/RadProUpdateService.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <esp_system.h>
#include <vector>

String WiFiPortalService::generateCsrfToken() const
{
    char buffer[33];
    const uint32_t a = esp_random();
    const uint32_t b = esp_random();
    const uint32_t c = esp_random();
    const uint32_t d = esp_random();
    snprintf(buffer,
             sizeof(buffer),
             "%08lx%08lx%08lx%08lx",
             static_cast<unsigned long>(a),
             static_cast<unsigned long>(b),
             static_cast<unsigned long>(c),
             static_cast<unsigned long>(d));
    return String(buffer);
}

void WiFiPortalService::ensureCsrfToken()
{
    if (!csrfToken_.length())
    {
        csrfToken_ = generateCsrfToken();
    }
}

String WiFiPortalService::csrfHiddenInput() const
{
    String html = F("<input type=\"hidden\" name=\"csrf\" value=\"");
    html += htmlEscape(csrfToken_);
    html += F("\" />");
    return html;
}

String WiFiPortalService::currentClientIp() const
{
    if (!manager_.server)
    {
        return String();
    }
    return manager_.server->client().remoteIP().toString();
}

void WiFiPortalService::rejectPortalPost(const char *route, int code, const String &message, bool jsonResponse)
{
    if (!manager_.server)
    {
        return;
    }

    log_.print(F("Rejected POST "));
    log_.print(route ? route : "<unknown>");
    log_.print(F(" from "));
    log_.print(currentClientIp().length() ? currentClientIp() : String("<unknown>"));
    log_.print(F(": "));
    log_.println(message);

    if (jsonResponse)
    {
        JsonDocument doc;
        doc["error"] = message;
        String body;
        serializeJson(doc, body);
        sendJson(code, body);
        return;
    }

    manager_.server->send(code, "text/plain", message + "\n");
}

bool WiFiPortalService::requirePortalPost(const char *route,
                                          std::initializer_list<const char *> requiredFields,
                                          bool jsonResponse)
{
    if (!manager_.server)
    {
        return false;
    }

    ensureCsrfToken();
    auto &server = *manager_.server;

    std::vector<const char *> expected;
    expected.reserve(requiredFields.size() + 1);
    expected.emplace_back(PortalSecurity::kCsrfFieldName);
    for (const char *field : requiredFields)
    {
        expected.emplace_back(field);
    }

    std::vector<String> present;
    present.reserve(server.args());
    for (uint8_t i = 0; i < server.args(); ++i)
    {
        present.emplace_back(server.argName(i));
    }

    const std::vector<String> missing = PortalSecurity::missingRequiredFields(expected, present);
    if (!missing.empty())
    {
        rejectPortalPost(route,
                         400,
                         String(F("Missing required POST field(s): ")) + PortalSecurity::joinFieldNames(missing),
                         jsonResponse);
        return false;
    }

    if (!PortalSecurity::isValidCsrfToken(server.arg(PortalSecurity::kCsrfFieldName), csrfToken_))
    {
        rejectPortalPost(route, 403, F("Invalid CSRF token."), jsonResponse);
        return false;
    }

    // Filesystem OTA and settings/restart actions must not interfere with a detector flash.
    if (radProUpdater_ &&
        ((radProUpdater_->ownsUsb() && !String(route).startsWith("/radpro-update/")) ||
         (radProUpdater_->blocksBridgeUpdate() && String(route).startsWith("/ota/"))))
    {
        rejectPortalPost(route, 409, "Finish or cancel the detector update first.", jsonResponse);
        return false;
    }

    return true;
}

void WiFiPortalService::logConfigSave(const char *route, const std::vector<String> &changedFields)
{
    PortalSecurity::logConfigSave(log_, route, currentClientIp(), changedFields);
}

std::vector<String> WiFiPortalService::collectChangedConfigFields(const AppConfig &before, const AppConfig &after) const
{
    std::vector<String> changed;

    // Appends the stringized member name when the value differs between the two configurations.
#define RADPRO_APPEND_CHANGED_FIELD(field) PortalSecurity::appendChangedField(changed, #field, before.field != after.field)
    RADPRO_APPEND_CHANGED_FIELD(deviceName);
    RADPRO_APPEND_CHANGED_FIELD(mqttEnabled);
    RADPRO_APPEND_CHANGED_FIELD(mqttHost);
    RADPRO_APPEND_CHANGED_FIELD(mqttPort);
    RADPRO_APPEND_CHANGED_FIELD(mqttClient);
    RADPRO_APPEND_CHANGED_FIELD(mqttUser);
    RADPRO_APPEND_CHANGED_FIELD(mqttPassword);
    RADPRO_APPEND_CHANGED_FIELD(mqttTopic);
    RADPRO_APPEND_CHANGED_FIELD(mqttFullTopic);
    RADPRO_APPEND_CHANGED_FIELD(readIntervalMs);
    RADPRO_APPEND_CHANGED_FIELD(usbRecoveryTimeoutSeconds);
    RADPRO_APPEND_CHANGED_FIELD(openSenseMapEnabled);
    RADPRO_APPEND_CHANGED_FIELD(openSenseBoxId);
    RADPRO_APPEND_CHANGED_FIELD(openSenseApiKey);
    RADPRO_APPEND_CHANGED_FIELD(openSenseTubeRateSensorId);
    RADPRO_APPEND_CHANGED_FIELD(openSenseDoseRateSensorId);
    RADPRO_APPEND_CHANGED_FIELD(gmcMapEnabled);
    RADPRO_APPEND_CHANGED_FIELD(gmcMapAccountId);
    RADPRO_APPEND_CHANGED_FIELD(gmcMapDeviceId);
    RADPRO_APPEND_CHANGED_FIELD(radmonEnabled);
    RADPRO_APPEND_CHANGED_FIELD(radmonUser);
    RADPRO_APPEND_CHANGED_FIELD(radmonPassword);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationEnabled);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationDeviceId);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationApiKey);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationUserId);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationUserPassword);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationMeasurementEnvironment);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationMeasurementHeight);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationLatitude);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationLongitude);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationAltitude);
    RADPRO_APPEND_CHANGED_FIELD(openRadiationAccuracy);
    RADPRO_APPEND_CHANGED_FIELD(safecastEnabled);
    RADPRO_APPEND_CHANGED_FIELD(safecastApiBaseUrl);
    RADPRO_APPEND_CHANGED_FIELD(safecastUseTestApi);
    RADPRO_APPEND_CHANGED_FIELD(safecastCustomApiBaseUrl);
    RADPRO_APPEND_CHANGED_FIELD(safecastApiKey);
    RADPRO_APPEND_CHANGED_FIELD(safecastDeviceId);
    RADPRO_APPEND_CHANGED_FIELD(safecastLatitude);
    RADPRO_APPEND_CHANGED_FIELD(safecastLongitude);
    RADPRO_APPEND_CHANGED_FIELD(safecastHeightCm);
    RADPRO_APPEND_CHANGED_FIELD(safecastLocationName);
    RADPRO_APPEND_CHANGED_FIELD(safecastUnit);
    RADPRO_APPEND_CHANGED_FIELD(safecastUploadIntervalSeconds);
    RADPRO_APPEND_CHANGED_FIELD(safecastDebug);
#undef RADPRO_APPEND_CHANGED_FIELD

    return changed;
}
