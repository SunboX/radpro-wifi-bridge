/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "ConfigPortal/PortalSecurity.h"
#include "ConfigPortal/WiFiPortalServiceInternal.h"
#include "OpenRadiation/OpenRadiationMeasurementMetadata.h"
#include "OpenRadiation/OpenRadiationPayload.h"
#include "OpenRadiation/OpenRadiationPortalLinks.h"
#include "OpenRadiation/OpenRadiationPortalView.h"
#include "OpenRadiation/OpenRadiationProtocol.h"
#include "Publishing/HttpPublishResponse.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFiClientSecure.h>
#include <cmath>
#include <cstdlib>
#include <time.h>
#include <vector>

namespace
{
/**
 * Reads the rest of an HTTP response body after the status line and headers were consumed.
 *
 * Blocks the calling task (polling every 10 ms) until the peer closes the connection or @p timeoutMs elapses
 * (wraparound-safe millis() arithmetic). Bytes beyond @p maxBytes are read and discarded so the connection
 * drains without growing the String.
 *
 * @param client Connected TLS client positioned at the start of the body.
 * @param timeoutMs Maximum wait in ms.
 * @param maxBytes Maximum number of body bytes kept.
 * @return Trimmed body text, possibly truncated or empty.
 */
String readHttpsBody(WiFiClientSecure &client, unsigned long timeoutMs, size_t maxBytes)
{
    String body;
    const unsigned long startedAt = millis();
    while ((millis() - startedAt) < timeoutMs)
    {
        while (client.available() > 0)
        {
            const int ch = client.read();
            if (ch < 0)
            {
                break;
            }
            if (body.length() < maxBytes)
            {
                const char text[2] = {static_cast<char>(ch), '\0'};
                body += text;
            }
        }

        if (!client.connected() && client.available() <= 0)
        {
            break;
        }

        delay(10);
        yield();
    }

    body.trim();
    return body;
}

/**
 * Formats a Unix time as an ISO 8601 UTC timestamp ("YYYY-MM-DDTHH:MM:SSZ").
 *
 * @param epoch Seconds since 1970-01-01; values <= 0 (clock not set) are rejected.
 * @param out Receives the timestamp on success; unchanged on failure.
 * @return false if @p epoch is not positive or cannot be converted.
 */
bool formatUtcTimestamp(time_t epoch, String &out)
{
    if (epoch <= 0)
    {
        return false;
    }

    struct tm tmUtc;
    if (!gmtime_r(&epoch, &tmUtc))
    {
        return false;
    }

    char buffer[32];
    size_t written = strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tmUtc);
    if (written == 0)
    {
        return false;
    }

    out = buffer;
    return true;
}

/**
 * Formats @p epoch for the dry-run preview, falling back to a fixed sample timestamp before SNTP has set the clock.
 *
 * @param epoch Seconds since 1970-01-01.
 * @param fallback Timestamp text used when @p epoch cannot be formatted; nullptr yields "".
 * @return ISO 8601 UTC timestamp or the fallback.
 */
String resolveDryRunTimestamp(time_t epoch, const char *fallback)
{
    String timestamp;
    if (formatUtcTimestamp(epoch, timestamp))
    {
        return timestamp;
    }
    return String(fallback ? fallback : "");
}

/**
 * Chooses the pulse counters for the dry-run preview: the live tube pulse count as the end value and 42 pulses
 * earlier as the start value, or the sample pair 100/142 when no live count is available.
 *
 * @param info Detector snapshot providing tubePulseCount.
 * @param startPulseCount Receives the start counter as decimal text.
 * @param endPulseCount Receives the end counter as decimal text.
 */
void resolveDryRunPulseWindow(const DeviceInfoSnapshot &info, String &startPulseCount, String &endPulseCount)
{
    uint32_t livePulseCount = 0;
    if (OpenRadiationMeasurementMetadata::tryParsePulseCount(info.tubePulseCount, livePulseCount))
    {
        endPulseCount = String(livePulseCount);
        startPulseCount = String(livePulseCount >= 42 ? (livePulseCount - 42) : 0);
        return;
    }

    startPulseCount = "100";
    endPulseCount = "142";
}

/**
 * Builds the OpenRadiation measurement payload that would be published, for preview only. Missing live data
 * is replaced by placeholders (apparatus "dry-run-preview", 0.1234 uSv/h, a 5-minute window ending now, a
 * fixed report UUID), and the API key and user password are redacted. Performs no network I/O.
 *
 * @param config Current OpenRadiation settings.
 * @param info Detector snapshot with live readings and identity.
 * @param outJson Receives the pretty-printed JSON on success.
 * @param outError Receives the validation error text on failure.
 * @return false if OpenRadiationPayload rejects the settings (missing API key or user credentials).
 */
bool buildOpenRadiationDryRunPayload(const AppConfig &config,
                                     const DeviceInfoSnapshot &info,
                                     String &outJson,
                                     String &outError)
{
    const String apparatusId = OpenRadiationProtocol::resolveApparatusId(config.openRadiationDeviceId, info.deviceId).length()
                                   ? OpenRadiationProtocol::resolveApparatusId(config.openRadiationDeviceId, info.deviceId)
                                   : String("dry-run-preview");

    float doseRate = info.tubeDoseRate.toFloat();
    if (!(doseRate > 0.0f))
    {
        doseRate = 0.1234f;
    }

    const time_t now = time(nullptr);
    const String startTime = resolveDryRunTimestamp(now > 300 ? (now - 300) : now, "2026-04-21T12:00:00Z");
    const String endTime = resolveDryRunTimestamp(now, "2026-04-21T12:05:00Z");

    String startPulseCount;
    String endPulseCount;
    resolveDryRunPulseWindow(info, startPulseCount, endPulseCount);

    JsonDocument doc;
    const OpenRadiationPayload::BuildError error = OpenRadiationPayload::buildPayloadDocument(
        doc,
        config,
        apparatusId,
        info.firmware.length() ? info.firmware : String(BRIDGE_FIRMWARE_VERSION),
        OpenRadiationProtocol::buildOrganisationReporting(BRIDGE_FIRMWARE_VERSION),
        "11111111-1111-4111-8111-111111111111",
        doseRate,
        startTime,
        endTime,
        startPulseCount,
        endPulseCount);
    if (error != OpenRadiationPayload::BuildError::None)
    {
        outError = OpenRadiationPayload::buildErrorText(error);
        return false;
    }

    OpenRadiationPayload::redactSecrets(doc);
    outJson.clear();
    serializeJsonPretty(doc, outJson);
    return true;
}
} // namespace

void WiFiPortalService::sendOpenRadiationForm(const String &message)
{
    if (!manager_.server)
    {
        return;
    }

    const PublisherHealthSnapshot health = openRadiationHealth_.snapshot();
    const String mapUrl = OpenRadiationPortalLinks::buildOpenRadiationMapUrl(
        config_.openRadiationLatitude,
        config_.openRadiationLongitude);
    const String latestPath = health.lastReportUuid.length() ? String("/openradiation/latest") : String();

    String html;
    html.reserve(3200);
    html += F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'/>"
              "<title>Configure OpenRadiation</title>"
              "<style>body{font-family:Arial,Helvetica,sans-serif;background:#111;color:#eee;margin:0;padding:24px;display:flex;justify-content:center;}"
              "h1{margin-top:0;}form{display:flex;flex-direction:column;gap:12px;width:100%;}"
              "label{font-weight:bold;}input,select{padding:8px;border-radius:4px;border:1px solid #666;background:#222;color:#eee;width:100%;}"
              "button{padding:10px;border:none;border-radius:4px;background:#2196F3;color:#fff;font-size:15px;cursor:pointer;width:100%;}"
              "button:hover{background:#1976D2;} .wrap{display:inline-block;min-width:260px;max-width:520px;width:100%;text-align:left;}"
              "p.notice{margin:0 0 12px 0;color:#8bc34a;} .toggle{display:flex;align-items:center;gap:10px;font-weight:normal;}"
              ".toggle input{width:auto;}</style>");
    html += WiFiPortalServiceDetail::kPortalHeadElement;
    html += F("</head><body class='invert'><div class='wrap'><h1>OpenRadiation Settings</h1>");

    if (message.length())
    {
        html += F("<p class='notice'>");
        html += message;
        html += F("</p>");
    }

    ensureCsrfToken();
    html += F("<form method='POST' action='/openradiation'>");
    html += csrfHiddenInput();
    html += F("<label class='toggle'><input id='orEnabled' name='orEnabled' type='checkbox' value='1'");
    if (config_.openRadiationEnabled)
    {
        html += F(" checked");
    }
    html += F("> Enable OpenRadiation publishing</label>");

    html += F("<label for='orDeviceId'>Apparatus ID / Device ID (optional)</label><input id='orDeviceId' name='orDeviceId' type='text' value='");
    html += htmlEscape(config_.openRadiationDeviceId);
    html += F("'/>");
    html += F("<p style='margin:-4px 0 0 0;color:#bbb;font-size:13px;'>Leave blank to use the connected detector&apos;s device ID automatically.</p>");

    html += F("<label for='orApiKey'>API Key</label><input id='orApiKey' name='orApiKey' type='password' value='");
    html += htmlEscape(config_.openRadiationApiKey);
    html += F("'/>");

    html += F("<label for='orUserId'>OpenRadiation User ID / Pseudo</label><input id='orUserId' name='orUserId' type='text' value='");
    html += htmlEscape(config_.openRadiationUserId);
    html += F("'/>");

    html += F("<label for='orUserPwd'>OpenRadiation User Password</label><input id='orUserPwd' name='orUserPwd' type='password' value='");
    html += htmlEscape(config_.openRadiationUserPassword);
    html += F("'/>");
    html += F("<p style='margin:-4px 0 0 0;color:#bbb;font-size:13px;'>The bridge stores these credentials locally in NVS, includes them in outgoing measurement payloads, and redacts them in dry-run previews.</p>");

    html += F("<label for='orLatitude'>Latitude</label><input id='orLatitude' name='orLatitude' type='number' step='0.000001' min='-90' max='90' value='");
    html += String(config_.openRadiationLatitude, 6);
    html += F("'/>");

    html += F("<label for='orLongitude'>Longitude</label><input id='orLongitude' name='orLongitude' type='number' step='0.000001' min='-180' max='180' value='");
    html += String(config_.openRadiationLongitude, 6);
    html += F("'/>");

    html += F("<label for='orAltitude'>Altitude (m, optional)</label><input id='orAltitude' name='orAltitude' type='number' step='0.1' value='");
    html += String(config_.openRadiationAltitude, 1);
    html += F("'/>");

    html += F("<label for='orAccuracy'>Position Accuracy (m, optional)</label><input id='orAccuracy' name='orAccuracy' type='number' step='0.1' min='0' value='");
    html += String(config_.openRadiationAccuracy, 1);
    html += F("'/>");

    html += F("<label for='orMeasurementEnvironment'>Measurement Environment</label><select id='orMeasurementEnvironment' name='orMeasurementEnvironment'>");
    html += F("<option value=''");
    if (!config_.openRadiationMeasurementEnvironment.length())
    {
        html += F(" selected");
    }
    html += F(">Unset</option>");
    html += OpenRadiationPortalView::buildMeasurementEnvironmentOptions(config_.openRadiationMeasurementEnvironment);
    html += F("</select>");

    html += F("<label for='orMeasurementHeight'>Measurement Height Above Ground (m, optional)</label><input id='orMeasurementHeight' name='orMeasurementHeight' type='number' step='0.1' min='0' max='100' value='");
    html += String(config_.openRadiationMeasurementHeight, 1);
    html += F("'/>");

    html += OpenRadiationPortalView::buildLinksSection(mapUrl, latestPath);
    html += F("<p style='margin:0 0 16px 0;'><a href='/openradiation/dry-run' target='_blank' rel='noopener'>Preview dry-run payload (redacted, no submission)</a></p>");
    html += F("<button type='submit'>Save OpenRadiation Settings</button></form>"
              "<form action='/' method='get' style='margin-top:20px;'><button class='btn btn-primary' type='submit'>Main menu</button></form>"
              "</div></body></html>");

    manager_.server->send(200, "text/html", html);
}

void WiFiPortalService::handleOpenRadiationPost()
{
    if (!manager_.server)
    {
        return;
    }

    auto &server = *manager_.server;
    bool enabled = server.hasArg("orEnabled") && server.arg("orEnabled") == "1";
    String deviceId = server.arg("orDeviceId");
    String apiKey = server.arg("orApiKey");
    String userId = server.arg("orUserId");
    String userPassword = server.arg("orUserPwd");
    String latStr = server.arg("orLatitude");
    String lonStr = server.arg("orLongitude");
    String altStr = server.arg("orAltitude");
    String accStr = server.arg("orAccuracy");
    String environmentStr = server.arg("orMeasurementEnvironment");
    String measurementHeightStr = server.arg("orMeasurementHeight");

    deviceId.trim();
    apiKey.trim();
    userId.trim();
    latStr.trim();
    lonStr.trim();
    altStr.trim();
    accStr.trim();
    environmentStr.trim();
    measurementHeightStr.trim();

    bool changed = false;
    std::vector<String> changedFields;
    if (config_.openRadiationEnabled != enabled)
    {
        config_.openRadiationEnabled = enabled;
        PortalSecurity::appendChangedField(changedFields, "openRadiationEnabled", true);
        changed = true;
    }
    bool fieldChanged = UpdateStringIfChanged(config_.openRadiationDeviceId, deviceId.c_str());
    PortalSecurity::appendChangedField(changedFields, "openRadiationDeviceId", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config_.openRadiationApiKey, apiKey.c_str());
    PortalSecurity::appendChangedField(changedFields, "openRadiationApiKey", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config_.openRadiationUserId, userId.c_str());
    PortalSecurity::appendChangedField(changedFields, "openRadiationUserId", fieldChanged);
    changed |= fieldChanged;
    if (config_.openRadiationUserPassword != userPassword)
    {
        config_.openRadiationUserPassword = userPassword;
        PortalSecurity::appendChangedField(changedFields, "openRadiationUserPassword", true);
        changed = true;
    }

    /**
     * Parses @p source with String::toFloat(), clamps it, and stores it in @p target if it differs by more than
     * 0.0005 (below the 6-decimal form precision noise). Records the change in changedFields.
     *
     * @param fieldName AppConfig field name for the change log.
     * @param target Setting to update.
     * @param source Trimmed form value; empty leaves @p target unchanged.
     * @param minValue Lower bound, inclusive.
     * @param maxValue Upper bound, inclusive.
     * @return true if @p target changed.
     */
    auto updateFloat = [&](const char *fieldName, float &target, const String &source, float minValue, float maxValue) {
        if (!source.length())
        {
            return false;
        }
        float parsed = source.toFloat();
        if (parsed < minValue)
        {
            parsed = minValue;
        }
        if (parsed > maxValue)
        {
            parsed = maxValue;
        }
        if (fabsf(parsed - target) > 0.0005f)
        {
            target = parsed;
            PortalSecurity::appendChangedField(changedFields, fieldName, true);
            return true;
        }
        return false;
    };

    changed |= updateFloat("openRadiationLatitude", config_.openRadiationLatitude, latStr, -90.0f, 90.0f);
    changed |= updateFloat("openRadiationLongitude", config_.openRadiationLongitude, lonStr, -180.0f, 180.0f);
    if (altStr.length())
    {
        float parsedAlt = altStr.toFloat();
        if (fabsf(parsedAlt - config_.openRadiationAltitude) > 0.05f)
        {
            config_.openRadiationAltitude = parsedAlt;
            PortalSecurity::appendChangedField(changedFields, "openRadiationAltitude", true);
            changed = true;
        }
    }
    if (accStr.length())
    {
        float parsedAcc = accStr.toFloat();
        if (parsedAcc < 0.0f)
        {
            parsedAcc = 0.0f;
        }
        if (fabsf(parsedAcc - config_.openRadiationAccuracy) > 0.05f)
        {
            config_.openRadiationAccuracy = parsedAcc;
            PortalSecurity::appendChangedField(changedFields, "openRadiationAccuracy", true);
            changed = true;
        }
    }

    if (!environmentStr.length())
    {
        fieldChanged = UpdateStringIfChanged(config_.openRadiationMeasurementEnvironment, "");
        PortalSecurity::appendChangedField(changedFields, "openRadiationMeasurementEnvironment", fieldChanged);
        changed |= fieldChanged;
    }
    else if (OpenRadiationMeasurementMetadata::isValidMeasurementEnvironment(environmentStr))
    {
        fieldChanged = UpdateStringIfChanged(config_.openRadiationMeasurementEnvironment, environmentStr.c_str());
        PortalSecurity::appendChangedField(changedFields, "openRadiationMeasurementEnvironment", fieldChanged);
        changed |= fieldChanged;
    }
    else
    {
        log_.println("OpenRadiation: invalid measurementEnvironment ignored.");
    }

    if (measurementHeightStr.length())
    {
        const char *rawHeight = measurementHeightStr.c_str();
        char *endHeight = nullptr;
        float parsedMeasurementHeight = strtof(rawHeight, &endHeight);
        if (endHeight == rawHeight || !endHeight || *endHeight != '\0' || !std::isfinite(parsedMeasurementHeight))
        {
            log_.println("OpenRadiation: invalid measurementHeight ignored.");
        }
        else
        {
            parsedMeasurementHeight = OpenRadiationMeasurementMetadata::clampMeasurementHeight(parsedMeasurementHeight);
            if (fabsf(parsedMeasurementHeight - config_.openRadiationMeasurementHeight) > 0.05f)
            {
                config_.openRadiationMeasurementHeight = parsedMeasurementHeight;
                PortalSecurity::appendChangedField(changedFields, "openRadiationMeasurementHeight", true);
                changed = true;
            }
        }
    }

    String message;
    if (changed)
    {
        if (store_.save(config_))
        {
            logConfigSave("/openradiation", changedFields);
            led_.clearFault(FaultCode::NvsWriteFailure);
            message = F("OpenRadiation settings saved.");
        }
        else
        {
            PortalSecurity::logConfigSaveFailure(log_, "/openradiation", currentClientIp(), changedFields);
            log_.println("Preferences write failed; OpenRadiation configuration not saved.");
            led_.activateFault(FaultCode::NvsWriteFailure);
            message = F("Failed to save settings.");
        }
    }
    else
    {
        message = F("No changes detected.");
    }

    sendOpenRadiationForm(message);
}

void WiFiPortalService::handleOpenRadiationDryRun()
{
    if (!manager_.server)
    {
        return;
    }

    String payload;
    String error;
    if (!buildOpenRadiationDryRunPayload(config_, deviceInfo_.snapshot(), payload, error))
    {
        JsonDocument doc;
        doc["error"] = String("OpenRadiation dry-run unavailable: ") + error;
        String body;
        serializeJsonPretty(doc, body);
        manager_.server->send(503, "application/json", body);
        return;
    }

    manager_.server->send(200, "application/json", payload);
}

void WiFiPortalService::handleOpenRadiationLatest()
{
    if (!manager_.server)
    {
        return;
    }

    const String reportUuid = openRadiationHealth_.snapshot().lastReportUuid;
    if (!reportUuid.length())
    {
        OpenRadiationPortalView::LatestMeasurementViewModel model;
        model.errorMessage = "No successful OpenRadiation publish has been recorded yet.";
        manager_.server->send(404, "text/html", OpenRadiationPortalView::buildLatestMeasurementPage(model));
        return;
    }

    const String requestPath = OpenRadiationProtocol::buildMeasurementLookupPath(reportUuid, config_.openRadiationApiKey);
    if (!requestPath.length())
    {
        OpenRadiationPortalView::LatestMeasurementViewModel model;
        model.errorMessage = "OpenRadiation lookup is unavailable because the API key or report UUID is missing.";
        manager_.server->send(503, "text/html", OpenRadiationPortalView::buildLatestMeasurementPage(model));
        return;
    }

    WiFiClientSecure client;
    client.setTimeout(15); // seconds (Arduino-ESP32 2.x WiFiClient/WiFiClientSecure::setTimeout)
    client.setInsecure();

    if (!client.connect(OpenRadiationProtocol::kRequestHost, 443))
    {
        OpenRadiationPortalView::LatestMeasurementViewModel model;
        model.errorMessage = "Could not connect to request.openradiation.net.";
        manager_.server->send(502, "text/html", OpenRadiationPortalView::buildLatestMeasurementPage(model));
        return;
    }

    String request;
    request.reserve(requestPath.length() + 200);
    request += "GET ";
    request += requestPath;
    request += " HTTP/1.1\r\nHost: ";
    request += OpenRadiationProtocol::kRequestHost;
    request += "\r\nConnection: close\r\nAccept: ";
    request += OpenRadiationProtocol::kAccept;
    request += "\r\nUser-Agent: RadPro-WiFi-Bridge/";
    request += BRIDGE_FIRMWARE_VERSION;
    request += "\r\n\r\n";

    if (client.print(request) != request.length())
    {
        OpenRadiationPortalView::LatestMeasurementViewModel model;
        model.errorMessage = "Failed to send the OpenRadiation lookup request.";
        manager_.server->send(502, "text/html", OpenRadiationPortalView::buildLatestMeasurementPage(model));
        return;
    }

    const auto response = HttpPublishResponse::readStatus(
        client,
        15000,
        []() { return millis(); },
        []() {
            delay(10);
            yield();
        });

    const String body = readHttpsBody(client, 1500, 2048);
    if (!response.success)
    {
        OpenRadiationPortalView::LatestMeasurementViewModel model;
        model.errorMessage = "OpenRadiation lookup failed with HTTP ";
        model.errorMessage += String(response.statusCode);
        model.errorMessage += ".";
        if (body.length())
        {
            model.errorMessage += " Response: ";
            model.errorMessage += body;
        }
        manager_.server->send(response.statusCode == 404 ? 404 : 502, "text/html", OpenRadiationPortalView::buildLatestMeasurementPage(model));
        return;
    }

    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, body);
    JsonObject data = doc["data"].as<JsonObject>();
    if (error || data.isNull())
    {
        OpenRadiationPortalView::LatestMeasurementViewModel model;
        model.errorMessage = "OpenRadiation lookup returned an unexpected JSON payload.";
        manager_.server->send(502, "text/html", OpenRadiationPortalView::buildLatestMeasurementPage(model));
        return;
    }

    OpenRadiationPortalView::LatestMeasurementViewModel model;
    model.reportUuid = data["reportUuid"] | reportUuid;
    model.startTime = data["startTime"] | String();
    model.valueText = String(data["value"] | 0.0f, 4) + " uSv/h";
    model.qualification = data["qualification"] | String();
    model.atypical = data["atypical"] | false;

    const float latitude = data["latitude"] | config_.openRadiationLatitude;
    const float longitude = data["longitude"] | config_.openRadiationLongitude;
    model.mapUrl = OpenRadiationPortalLinks::buildOpenRadiationMapUrl(latitude, longitude);

    manager_.server->send(200, "text/html", OpenRadiationPortalView::buildLatestMeasurementPage(model));
}
