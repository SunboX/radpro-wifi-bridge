// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "OpenSenseMap/OpenSenseMapPublisher.h"
#include "OpenSenseMap/OpenSenseMapBackoff.h"
#include "OpenSenseMap/OpenSenseMapTls.h"
#include "OpenSenseMap/OpenSenseMapRequest.h"
#include "OpenSenseMap/OpenSenseMapPortalLinks.h"
#include "ConfigPortal/PortalSecurity.h"
#include "Network/ClientTimeout.h"
#include "Publishing/HttpPublishResponse.h"
#include <WiFi.h>
#include <ArduinoJson.h>
#include "ConfigPortal/WiFiPortalService.h"
#include <WebServer.h>
#include "Led/LedController.h"
#include "Runtime/MillisDeadline.h"

namespace
{
    constexpr const char *kOpenSenseMapRootCa =
        "-----BEGIN CERTIFICATE-----\n"
        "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\n"
        "-----END CERTIFICATE-----\n";
}

namespace
{
    constexpr const char *kHost = OpenSenseMapRequest::kHost;
    constexpr uint16_t kPort = 443;
    constexpr unsigned long kMinPublishGapMs = OpenSenseMapBackoff::kMinPublishGapMs;
    constexpr unsigned long kResponseWaitMs = 60000;

    /**
     * Reads the last mbedTLS error of a client and logs it if there is one.
     *
     * @param log Log sink for the error line.
     * @param client TLS client whose `lastError()` is queried.
     * @param context Operation name for the log line, such as "connect";
     *        must not be null.
     * @param errText Optional output for the error description (at most 127
     *        characters); set even when there is no error. May be null.
     * @return Negative mbedTLS error code, or 0 if there is no error.
     */
    int logTlsError(Print &log, WiFiClientSecure &client, const char *context, String *errText = nullptr)
    {
        char err[128] = {0};
        int code = OpenSenseMapTls::normalizeMbedTlsErrorCode(
            client.lastError(err, sizeof(err)));
        if (errText)
        {
            *errText = err;
        }
        if (code == 0)
        {
            return 0;
        }

        log.print(F("OpenSenseMap: "));
        log.print(context);
        log.print(F(" TLS error "));
        log.print(code);
        if (err[0])
        {
            log.print(F(" ("));
            log.print(err);
            log.print(F(")"));
        }
        log.println();
        return code;
    }
}

OpenSenseMapPublisher::OpenSenseMapPublisher(AppConfig &config, Print &log, const char *bridgeVersion, PublisherHealth &health)
    : config_(config),
      log_(log),
      bridgeVersion_(bridgeVersion ? bridgeVersion : ""),
      health_(health)
{
}

void OpenSenseMapPublisher::begin()
{
    updateConfig();
    syncHealthState();
}

void OpenSenseMapPublisher::updateConfig()
{
    // No-op for now; pending values are populated via onCommandResult.
    // Leaving this hook in case we need to react to config changes later.
    syncHealthState();
}

void OpenSenseMapPublisher::loop()
{
    syncHealthState();
    if (awaitingResponse_ && (paused_ || cancelResponse_ || !isEnabled()))
    {
        client_.stop();
        awaitingResponse_ = false;
        cancelResponse_ = false;
    }
    if (paused_)
    {
        return;
    }
    if (awaitingResponse_)
    {
        pollResponse();
    }
    else
    {
        publishPending();
    }
}

void OpenSenseMapPublisher::setPaused(bool paused)
{
    paused_ = paused;
    if (paused_)
    {
        client_.stop();
        awaitingResponse_ = false;
    }
}

void OpenSenseMapPublisher::clearPendingData()
{
    cancelResponse_ = true;
    pendingTubeValue_ = "";
    pendingDoseValue_ = "";
    haveTubeValue_ = false;
    haveDoseValue_ = false;
    pendingPublish_ = false;
    suppressUntilMs_ = 0;
    consecutiveFailures_ = 0;
    lastTlsErrorCode_ = 0;
    lastTlsErrorText_.clear();
    syncHealthState();
}

void OpenSenseMapPublisher::onCommandResult(DeviceManager::CommandType type, const String &value)
{
    if (paused_)
    {
        return;
    }
    if (!value.length())
    {
        return;
    }

    switch (type)
    {
    case DeviceManager::CommandType::TubeRate:
        pendingTubeValue_ = value;
        haveTubeValue_ = true;
        // Tube values on their own are not published until we also have a dose reading.
        break;
    case DeviceManager::CommandType::TubeDoseRate:
        ++measurementGeneration_;
        pendingDoseValue_ = value;
        haveDoseValue_ = true;
        if (haveTubeValue_)
        {
            pendingPublish_ = true;
            suppressUntilMs_ = OpenSenseMapBackoff::preserveActiveSuppression(
                millis(),
                suppressUntilMs_);
        }
        break;
    default:
        break;
    }
    syncHealthState();
}

bool OpenSenseMapPublisher::isEnabled() const
{
    if (!config_.openSenseMapEnabled)
    {
        return false;
    }
    if (!config_.openSenseBoxId.length())
    {
        return false;
    }
    if (!config_.openSenseApiKey.length())
    {
        return false;
    }
    return true;
}

bool OpenSenseMapPublisher::publishPending()
{
    cancelResponse_ = false;
    if (paused_)
    {
        syncHealthState();
        return true;
    }
    if (!pendingPublish_)
    {
        syncHealthState();
        return false;
    }

    if (!isEnabled())
    {
        syncHealthState();
        return true; // treat as handled to avoid spinning
    }

    if (WiFi.status() != WL_CONNECTED)
    {
        syncHealthState();
        return true;
    }

    unsigned long now = millis();
    if (MillisDeadline::pending(now, suppressUntilMs_))
    {
        syncHealthState();
        return true;
    }

    if (now - lastAttemptMs_ < kMinPublishGapMs)
    {
        syncHealthState();
        return true;
    }

    if (!haveTubeValue_ || !haveDoseValue_)
    {
        pendingPublish_ = false;
        syncHealthState();
        return true;
    }

    uploadedGeneration_ = measurementGeneration_;
    payloadDoc_.clear();
    JsonArray arr = payloadDoc_.to<JsonArray>();
    JsonObject tubeObj = arr.add<JsonObject>();
    tubeObj["sensor"] = config_.openSenseTubeRateSensorId;
    tubeObj["value"] = pendingTubeValue_;
    JsonObject doseObj = arr.add<JsonObject>();
    doseObj["sensor"] = config_.openSenseDoseRateSensorId;
    doseObj["value"] = pendingDoseValue_;

    log_.print("OpenSenseMap: POST tube=");
    log_.print(pendingTubeValue_);
    log_.print(" dose=");
    log_.println(pendingDoseValue_);

    lastTlsErrorCode_ = 0;
    lastTlsErrorText_.clear();
    lastAttemptMs_ = now;
    health_.noteAttempt(now);
    if (!sendPayload(payloadDoc_))
    {
        finishUpload(false);
    }
    syncHealthState();
    return true;
}

void OpenSenseMapPublisher::finishUpload(bool success)
{
    client_.stop();
    awaitingResponse_ = false;
    if (success)
    {
        // USB replies can update the queue while the HTTP response is pending.
        // Keep those newer readings for the next upload.
        if (measurementGeneration_ == uploadedGeneration_)
        {
            pendingPublish_ = false;
            haveTubeValue_ = false;
            haveDoseValue_ = false;
        }
        lastAttemptMs_ = millis();
        consecutiveFailures_ = 0;
        suppressUntilMs_ = 0;
    }
    else
    {
        if (consecutiveFailures_ < 8)
        {
            ++consecutiveFailures_;
        }
        const unsigned long backoff = OpenSenseMapBackoff::retryDelayMs(
            consecutiveFailures_, health_.snapshot().lastStatusCode) +
            static_cast<unsigned long>(random(0, 1000));
        suppressUntilMs_ = MillisDeadline::after(millis(), backoff);
        log_.print(F("OpenSenseMap: will retry in "));
        log_.print(backoff / 1000);
        log_.println(F("s"));
        if (OpenSenseMapTls::isCtrDrbgInputTooLarge(lastTlsErrorCode_))
        {
            log_.println(F("OpenSenseMap: TLS CTR_DRBG input-too-large; reboot or check Wi-Fi stability/time sync. This is an ESP32 mbedTLS quirk."));
        }
    }
    syncHealthState();
}

void OpenSenseMapPublisher::syncHealthState()
{
    health_.setEnabled(isEnabled());
    health_.setPaused(paused_);
    health_.setPending(pendingPublish_);
}

void OpenSenseMapPublisher::HandlePortalPost(WebServer &server,
                                             AppConfig &config,
                                             AppConfigStore &store,
                                             LedController &led,
                                             Print &log,
                                             String &message)
{
    bool enabled = server.hasArg("osemEnabled") && server.arg("osemEnabled") == "1";
    String boxId = server.arg("osemBoxId");
    String apiKey = server.arg("osemApiKey");
    String rateId = server.arg("osemRate");
    String doseId = server.arg("osemDose");

    boxId.trim();
    apiKey.trim();
    rateId.trim();
    doseId.trim();

    bool changed = false;
    std::vector<String> changedFields;
    if (config.openSenseMapEnabled != enabled)
    {
        config.openSenseMapEnabled = enabled;
        PortalSecurity::appendChangedField(changedFields, "openSenseMapEnabled", true);
        changed = true;
    }
    bool fieldChanged = UpdateStringIfChanged(config.openSenseBoxId, boxId.c_str());
    PortalSecurity::appendChangedField(changedFields, "openSenseBoxId", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.openSenseApiKey, apiKey.c_str());
    PortalSecurity::appendChangedField(changedFields, "openSenseApiKey", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.openSenseTubeRateSensorId, rateId.c_str());
    PortalSecurity::appendChangedField(changedFields, "openSenseTubeRateSensorId", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.openSenseDoseRateSensorId, doseId.c_str());
    PortalSecurity::appendChangedField(changedFields, "openSenseDoseRateSensorId", fieldChanged);
    changed |= fieldChanged;

    if (changed)
    {
        if (store.save(config))
        {
            PortalSecurity::logConfigSave(log, "/osem", server.client().remoteIP().toString(), changedFields);
            led.clearFault(FaultCode::NvsWriteFailure);
            message = F("OpenSenseMap settings saved.");
        }
        else
        {
            PortalSecurity::logConfigSaveFailure(log, "/osem", server.client().remoteIP().toString(), changedFields);
            log.println("Preferences write failed; OpenSenseMap configuration not saved.");
            led.activateFault(FaultCode::NvsWriteFailure);
            message = F("Failed to save settings to NVS.");
        }
        return;
    }

    message = F("No changes detected.");
}

void OpenSenseMapPublisher::SendPortalForm(WiFiPortalService &portal, const String &message)
{
    if (!portal.manager_.server)
    {
        return;
    }

    String notice = WiFiPortalService::htmlEscape(message);
    const String boxUrl = OpenSenseMapPortalLinks::buildOpenSenseMapBoxUrl(
        portal.config_.openSenseBoxId);
    const String rateSettingsUrl = OpenSenseMapPortalLinks::buildOpenSenseMapSensorSettingsUrl(
        portal.config_.openSenseBoxId,
        portal.config_.openSenseTubeRateSensorId);
    const String doseSettingsUrl = OpenSenseMapPortalLinks::buildOpenSenseMapSensorSettingsUrl(
        portal.config_.openSenseBoxId,
        portal.config_.openSenseDoseRateSensorId);
    WiFiPortalService::TemplateReplacements vars = {
        {"{{NOTICE_CLASS}}", notice.length() ? String() : String("hidden")},
        {"{{NOTICE_TEXT}}", notice},
        {"{{OSEM_ENABLED_CHECKED}}", portal.config_.openSenseMapEnabled ? String("checked") : String()},
        {"{{OSEM_BOX_ID}}", WiFiPortalService::htmlEscape(portal.config_.openSenseBoxId)},
        {"{{OSEM_BOX_LINK_CLASS}}", boxUrl.length() ? String() : String("hidden")},
        {"{{OSEM_BOX_URL}}", WiFiPortalService::htmlEscape(boxUrl)},
        {"{{OSEM_API_KEY}}", WiFiPortalService::htmlEscape(portal.config_.openSenseApiKey)},
        {"{{OSEM_RATE_ID}}", WiFiPortalService::htmlEscape(portal.config_.openSenseTubeRateSensorId)},
        {"{{OSEM_DOSE_ID}}", WiFiPortalService::htmlEscape(portal.config_.openSenseDoseRateSensorId)},
        {"{{OSEM_RATE_SETTINGS_CLASS}}", rateSettingsUrl.length() ? String() : String("hidden")},
        {"{{OSEM_RATE_SETTINGS_URL}}", WiFiPortalService::htmlEscape(rateSettingsUrl)},
        {"{{OSEM_DOSE_SETTINGS_CLASS}}", doseSettingsUrl.length() ? String() : String("hidden")},
        {"{{OSEM_DOSE_SETTINGS_URL}}", WiFiPortalService::htmlEscape(doseSettingsUrl)}};

    portal.appendCommonTemplateVars(vars);
    portal.sendTemplate("/portal/osem.html", vars);
}

bool OpenSenseMapPublisher::sendPayload(const JsonDocument &payload)
{
    auto &client = client_;
    client.stop();
    // 3 s per socket operation, 5 s for the TLS handshake (docs/wifi-recovery.md).
    // setHandshakeTimeout() still takes seconds in Arduino-ESP32 3.x.
    ClientTimeout::apply(client, 3000);
    client.setHandshakeTimeout(5);
    client.setCACert(kOpenSenseMapRootCa);

    if (!client.connect(kHost, kPort, 3000))
    {
        log_.println("OpenSenseMap: connect failed.");
        lastTlsErrorCode_ = logTlsError(log_, client, "connect", &lastTlsErrorText_);
        health_.noteFailure(
            millis(),
            lastTlsErrorText_.length() ? lastTlsErrorText_ : String("connect failed"),
            0,
            String(),
            lastTlsErrorText_);
        return false;
    }

    const auto sent = OpenSenseMapRequest::send(
        client, payload, config_.openSenseBoxId.c_str(),
        config_.openSenseApiKey.c_str(), bridgeVersion_.c_str());
    if (sent != OpenSenseMapRequest::Result::Sent)
    {
        const char *error = sent == OpenSenseMapRequest::Result::TooLarge
                                ? "request too large"
                                : "incomplete request write";
        log_.print("OpenSenseMap: ");
        log_.println(error);
        health_.noteFailure(millis(), error);
        return false;
    }

    responseStartedAt_ = millis();
    responseReader_.begin(responseStartedAt_, kResponseWaitMs);
    awaitingResponse_ = true;
    return true;
}

void OpenSenseMapPublisher::pollResponse()
{
    if (!responseReader_.poll(client_, millis()))
    {
        return;
    }
    const auto &response = responseReader_.result();
    const uint32_t elapsed = millis() - responseStartedAt_;
    if (!response.success)
    {
        switch (response.failure)
        {
        case HttpPublishResponse::FailureKind::NoResponse:
            log_.print(F("OpenSenseMap: no response before "));
            if (client_.connected())
            {
                log_.println(F("timeout"));
            }
            else
            {
                log_.println(F("disconnect"));
            }
            health_.noteFailure(millis(), "no response", 0, response.statusLine, response.trace);
            break;
        case HttpPublishResponse::FailureKind::InvalidStatusLine:
            log_.print("OpenSenseMap: unexpected status line: ");
            log_.println(response.statusLine.length() ? response.statusLine : String("<empty>"));
            if (response.trace.length())
            {
                log_.print("OpenSenseMap: response trace: ");
                log_.println(response.trace);
            }
            health_.noteFailure(millis(), "invalid status line", 0, response.statusLine, response.trace);
            break;
        case HttpPublishResponse::FailureKind::HttpError:
            log_.print("OpenSenseMap: HTTP ");
            log_.println(response.statusCode);
            health_.noteFailure(millis(), "http error", response.statusCode, response.statusLine, response.trace);
            break;
        case HttpPublishResponse::FailureKind::ReadError:
            log_.println("OpenSenseMap: response read error.");
            health_.noteFailure(millis(), "read error", 0, response.statusLine, response.trace);
            break;
        case HttpPublishResponse::FailureKind::None:
            break;
        }
        log_.print(F("OpenSenseMap: response wait "));
        log_.print(elapsed);
        log_.println(F("ms"));
        finishUpload(false);
        return;
    }

    health_.noteSuccess(millis(), response.statusCode, response.statusLine);

    if (elapsed >= 5000)
    {
        log_.print(F("OpenSenseMap: slow response accepted after "));
        log_.print(elapsed);
        log_.println(F("ms"));
    }
    finishUpload(true);
}
