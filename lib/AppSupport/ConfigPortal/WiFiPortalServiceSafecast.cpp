/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "ConfigPortal/PortalSecurity.h"
#include "Safecast/SafecastConfig.h"
#include "Safecast/SafecastLogRedaction.h"
#include "Safecast/SafecastProtocol.h"
#include "Safecast/SafecastPublisher.h"

#include <Arduino.h>
#include <cstdlib>
#include <vector>

namespace
{
/**
 * Parses a decimal integer that fills the whole (trimmed) text.
 *
 * Uses std::strtoul(), so a leading '+' or '-' is accepted ("-1" wraps to a large value) and overflow is
 * not detected; range checks are left to SafecastConfig::resolve().
 *
 * @param text Input such as a form field value.
 * @param out Receives the value on success; unchanged on failure.
 * @return false if the text is empty or contains anything besides the number.
 */
bool parseUnsignedText(const String &text, uint32_t &out)
{
    String trimmed = text;
    trimmed.trim();
    if (!trimmed.length())
    {
        return false;
    }

    char *end = nullptr;
    const unsigned long parsed = std::strtoul(trimmed.c_str(), &end, 10);
    if (!end || end == trimmed.c_str() || *end != '\0')
    {
        return false;
    }
    out = static_cast<uint32_t>(parsed);
    return true;
}

/**
 * Escapes &, <, >, " and ' for HTML text (same rules as WiFiPortalService::htmlEscape()).
 *
 * @param value Raw text.
 * @return Escaped copy.
 */
String escapeHtml(const String &value)
{
    String out;
    for (size_t i = 0; i < value.length(); ++i)
    {
        const char c = value[i];
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&#39;";
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

/**
 * Formats a Safecast test-upload result as an HTML block for the {{RESULT_BLOCK}} placeholder: a success or
 * error headline plus the status line, HTTP code, or error message, followed by the response body. All
 * server-provided text is HTML-escaped.
 *
 * @param result Result returned by SafecastPublisher::sendTestUpload().
 * @return HTML fragment that can be inserted verbatim.
 */
String formatSafecastResultHtml(const SafecastPublisher::UploadResult &result)
{
    String html;
    html += "<div class='result-block";
    html += result.success ? " success" : " error";
    html += "'>";
    html += "<strong>";
    html += result.success ? "Safecast Test-Upload erfolgreich." : "Safecast Test-Upload fehlgeschlagen.";
    html += "</strong><pre>";

    if (result.statusLine.length())
    {
        html += escapeHtml(result.statusLine);
    }
    else if (result.statusCode > 0)
    {
        String statusText = "HTTP ";
        statusText += String(result.statusCode);
        html += escapeHtml(statusText);
    }
    else if (result.errorMessage.length())
    {
        html += escapeHtml(result.errorMessage);
    }
    else
    {
        html += "No response";
    }

    if (result.responseBody.length())
    {
        html += "\n\n";
        html += escapeHtml(result.responseBody);
    }
    html += "</pre></div>";
    return html;
}
} // namespace

void WiFiPortalService::sendSafecastForm(const AppConfig &viewConfig,
                                         const String &message,
                                         const String &resultHtml)
{
    if (!manager_.server)
    {
        return;
    }

    const String apiKeyPlaceholder = SafecastLogRedaction::maskSecretForDisplay(viewConfig.safecastApiKey);
    const String effectiveBaseUrl = SafecastProtocol::resolveBaseUrl(
        viewConfig.safecastApiBaseUrl,
        viewConfig.safecastUseTestApi,
        viewConfig.safecastCustomApiBaseUrl);

    TemplateReplacements vars = {
        {"{{NOTICE_CLASS}}", message.length() ? String() : String("hidden")},
        {"{{NOTICE_TEXT}}", htmlEscape(message)},
        {"{{RESULT_BLOCK}}", resultHtml},
        {"{{SAFECAST_ENABLED_CHECKED}}", viewConfig.safecastEnabled ? String("checked") : String()},
        {"{{SAFECAST_API_BASE_URL}}", htmlEscape(viewConfig.safecastApiBaseUrl)},
        {"{{SAFECAST_EFFECTIVE_API_BASE_URL}}", htmlEscape(effectiveBaseUrl)},
        {"{{SAFECAST_API_KEY_PLACEHOLDER}}", htmlEscape(apiKeyPlaceholder)},
        {"{{SAFECAST_DEVICE_ID}}", htmlEscape(viewConfig.safecastDeviceId)},
        {"{{SAFECAST_LATITUDE}}", htmlEscape(viewConfig.safecastLatitude)},
        {"{{SAFECAST_LONGITUDE}}", htmlEscape(viewConfig.safecastLongitude)},
        {"{{SAFECAST_HEIGHT_CM}}", htmlEscape(viewConfig.safecastHeightCm)},
        {"{{SAFECAST_LOCATION_NAME}}", htmlEscape(viewConfig.safecastLocationName)},
        {"{{SAFECAST_UNIT_CPM_CHECKED}}", viewConfig.safecastUnit.equalsIgnoreCase("cpm") ? String("checked") : String()},
        {"{{SAFECAST_UNIT_USV_CHECKED}}", viewConfig.safecastUnit.equalsIgnoreCase("usv") ? String("checked") : String()},
        {"{{SAFECAST_UPLOAD_INTERVAL_SECONDS}}", String(viewConfig.safecastUploadIntervalSeconds)},
        {"{{SAFECAST_USE_TEST_API_CHECKED}}", viewConfig.safecastUseTestApi ? String("checked") : String()},
        {"{{SAFECAST_CUSTOM_API_BASE_URL}}", htmlEscape(viewConfig.safecastCustomApiBaseUrl)},
        {"{{SAFECAST_DEBUG_CHECKED}}", viewConfig.safecastDebug ? String("checked") : String()}};

    appendCommonTemplateVars(vars);
    sendTemplate("/portal/safecast.html", vars);
}

void WiFiPortalService::handleSafecastPost()
{
    if (!manager_.server)
    {
        return;
    }

    auto &server = *manager_.server;
    AppConfig candidate = config_;

    candidate.safecastEnabled = server.hasArg("safecastEnabled") && server.arg("safecastEnabled") == "1";
    candidate.safecastUseTestApi = server.hasArg("safecastUseTestApi") && server.arg("safecastUseTestApi") == "1";
    candidate.safecastDebug = server.hasArg("safecastDebug") && server.arg("safecastDebug") == "1";

    String action = server.arg("safecastAction");
    String baseUrl = server.arg("safecastApiBaseUrl");
    String customBaseUrl = server.arg("safecastCustomApiBaseUrl");
    String apiKey = server.arg("safecastApiKey");
    String deviceId = server.arg("safecastDeviceId");
    String latitude = server.arg("safecastLatitude");
    String longitude = server.arg("safecastLongitude");
    String heightCm = server.arg("safecastHeightCm");
    String locationName = server.arg("safecastLocationName");
    String unit = server.arg("safecastUnit");
    String uploadInterval = server.arg("safecastUploadIntervalSeconds");

    action.trim();
    baseUrl.trim();
    customBaseUrl.trim();
    apiKey.trim();
    deviceId.trim();
    latitude.trim();
    longitude.trim();
    heightCm.trim();
    locationName.trim();
    unit.trim();
    uploadInterval.trim();

    candidate.safecastApiBaseUrl = baseUrl.length()
                                       ? SafecastProtocol::normalizeBaseUrl(baseUrl)
                                       : String(SafecastProtocol::kProductionApiBaseUrl);
    candidate.safecastCustomApiBaseUrl = customBaseUrl.length()
                                             ? SafecastProtocol::normalizeBaseUrl(customBaseUrl)
                                             : String();
    if (apiKey.length())
    {
        candidate.safecastApiKey = apiKey;
    }
    candidate.safecastDeviceId = deviceId;
    candidate.safecastLatitude = latitude;
    candidate.safecastLongitude = longitude;
    candidate.safecastHeightCm = heightCm;
    candidate.safecastLocationName = locationName;
    candidate.safecastUnit = unit;

    uint32_t uploadIntervalSeconds = 0;
    if (!parseUnsignedText(uploadInterval, uploadIntervalSeconds))
    {
        sendSafecastForm(candidate, "Upload interval must be numeric.");
        return;
    }
    candidate.safecastUploadIntervalSeconds = uploadIntervalSeconds;

    SafecastConfig::ResolvedConfig resolved;
    const bool requirePublishableFields = candidate.safecastEnabled || action == "test";
    const SafecastConfig::Error validationError = SafecastConfig::resolve(candidate, resolved, requirePublishableFields);
    if (validationError != SafecastConfig::Error::None)
    {
        sendSafecastForm(candidate, SafecastConfig::errorText(validationError));
        return;
    }

    if (action == "test")
    {
        if (!safecastPublisher_)
        {
            sendSafecastForm(candidate, "Safecast test upload is unavailable.");
            return;
        }

        const SafecastPublisher::UploadResult result = safecastPublisher_->sendTestUpload(candidate);
        String message = result.success ? String("Safecast test upload finished.") : String();
        if (!result.success && !result.statusCode && result.errorMessage.length())
        {
            message = result.errorMessage;
        }
        sendSafecastForm(candidate, message, formatSafecastResultHtml(result));
        return;
    }

    const std::vector<String> changedFields = collectChangedConfigFields(config_, candidate);
    config_ = candidate;
    if (store_.save(config_))
    {
        refreshParameters();
        logConfigSave("/safecast", changedFields);
        led_.clearFault(FaultCode::NvsWriteFailure);
        sendSafecastForm(config_, "Safecast settings saved.");
        return;
    }

    PortalSecurity::logConfigSaveFailure(log_, "/safecast", currentClientIp(), changedFields);
    log_.println("Preferences write failed; Safecast configuration not saved.");
    led_.activateFault(FaultCode::NvsWriteFailure);
    sendSafecastForm(candidate, "Failed to save settings.");
}
