/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "ConfigPortal/PortalRestartPolicy.h"
#include "GmcMap/GmcMapPublisher.h"
#include "Logging/BridgePanicRecorder.h"
#include "Logging/LogCursorWindow.h"
#include "Mqtt/MqttPublisher.h"
#include "OpenSenseMap/OpenSenseMapPublisher.h"
#include "RadProUpdate/RadProUpdateService.h"
#include "Radmon/RadmonPublisher.h"
#include "Safecast/SafecastPublisher.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <cstdlib>
#include <esp_ota_ops.h>
#include <vector>

void WiFiPortalService::attachParameters()
{
    if (paramsAttached_)
    {
        log_.println(F("attachParameters(): parameters already attached; skipping."));
        return;
    }

    log_.println(F("attachParameters(): registering custom portal routes."));

    ensureMenuHtmlLoaded();
    if (menuHtml_.length())
    {
        log_.print(F("Applying custom menu HTML ("));
        log_.print(menuHtml_.length());
        log_.println(F(" bytes)."));
        applyMenuHtmlForLocale(resolvePortalLocale());
    }
    else
    {
        log_.println(F("Custom menu HTML missing; Wi-Fi portal menu will only show default entries."));
    }

    // WiFiManager invokes this callback each time it creates its WebServer (config portal or web portal),
    // so the custom routes are registered again on every portal start.
    manager_.setWebServerCallback([this]()
                                  {
        log_.println(F("Web server callback invoked; registering custom portal routes."));
        if (!manager_.server)
        {
            log_.println(F("manager_.server is null; cannot register custom routes."));
            return;
        }
        routesRegistered_ = true;
        registerRadProUpdateRoutes();
        log_.println(F("Custom Wi-Fi portal routes: /mqtt /osem /radmon /openradiation /openradiation/dry-run /openradiation/latest /gmc /safecast /metrics /device /device.json /bridge /bridge.json /usb-recovery /backup /backup.json /backup/restore /logs /logs.json /ota /ota/status /ota/fetch /ota/upload/* /restart"));

        manager_.server->on("/favicon.ico", HTTP_GET, [this]() {
            if (!sendStaticFile("/portal/favicon.ico", "image/x-icon"))
            {
                sendTemplateError("/portal/favicon.ico");
            }
        });

        manager_.server->on("/portal/icon.svg", HTTP_GET, [this]() {
            if (!sendStaticFile("/portal/icon.svg", "image/svg+xml"))
            {
                sendTemplateError("/portal/icon.svg");
            }
        });

        manager_.server->on("/portal/apple-touch-icon.png", HTTP_GET, [this]() {
            if (!sendStaticFile("/portal/apple-touch-icon.png", "image/png"))
            {
                sendTemplateError("/portal/apple-touch-icon.png");
            }
        });

        manager_.server->on("/portal/safari-pinned-tab.svg", HTTP_GET, [this]() {
            if (!sendStaticFile("/portal/safari-pinned-tab.svg", "image/svg+xml"))
            {
                sendTemplateError("/portal/safari-pinned-tab.svg");
            }
        });

        manager_.server->on("/mqtt", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /mqtt"));
            MqttPublisher::SendPortalForm(*this);
        });

        manager_.server->on("/portal/portal.css", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/portal.css"));
            if (!sendStaticFile("/portal/portal.css", "text/css"))
            {
                sendTemplateError("/portal/portal.css");
            }
        });

        manager_.server->on("/portal/portal-head-bootstrap.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/portal-head-bootstrap.js"));
            if (!sendStaticFile("/portal/portal-head-bootstrap.js", "application/javascript"))
            {
                sendTemplateError("/portal/portal-head-bootstrap.js");
            }
        });

        manager_.server->on("/portal/js/device-info.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/js/device-info.js"));
            if (!sendStaticFile("/portal/js/device-info.js", "application/javascript"))
            {
                sendTemplateError("/portal/js/device-info.js");
            }
        });

        manager_.server->on("/portal/js/bridge-info.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/js/bridge-info.js"));
            if (!sendStaticFile("/portal/js/bridge-info.js", "application/javascript"))
            {
                sendTemplateError("/portal/js/bridge-info.js");
            }
        });

        manager_.server->on("/portal/js/backup-page.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/js/backup-page.js"));
            if (!sendStaticFile("/portal/js/backup-page.js", "application/javascript"))
            {
                sendTemplateError("/portal/js/backup-page.js");
            }
        });

        manager_.server->on("/portal/js/log-console.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/js/log-console.js"));
            if (!sendStaticFile("/portal/js/log-console.js", "application/javascript"))
            {
                sendTemplateError("/portal/js/log-console.js");
            }
        });

        manager_.server->on("/portal/portal-locale.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/portal-locale.js"));
            if (!sendStaticFile("/portal/portal-locale.js", "application/javascript"))
            {
                sendTemplateError("/portal/portal-locale.js");
            }
        });

        manager_.server->on("/portal/locales/en.json", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/locales/en.json"));
            if (!sendStaticFile("/portal/locales/en.json", "application/json"))
            {
                sendTemplateError("/portal/locales/en.json");
            }
        });

        manager_.server->on("/portal/locales/de.json", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/locales/de.json"));
            if (!sendStaticFile("/portal/locales/de.json", "application/json"))
            {
                sendTemplateError("/portal/locales/de.json");
            }
        });

        manager_.server->on("/portal/js/ota-page.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/js/ota-page.js"));
            if (!sendStaticFile("/portal/js/ota-page.js", "application/javascript"))
            {
                sendTemplateError("/portal/js/ota-page.js");
            }
        });

        manager_.server->on("/portal/js/jszip.min.js", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /portal/js/jszip.min.js"));
            if (!sendStaticFile("/portal/js/jszip.min.js", "application/javascript"))
            {
                sendTemplateError("/portal/js/jszip.min.js");
            }
        });

        manager_.server->on("/mqtt", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /mqtt"));
            if (!manager_.server)
            {
                return;
            }
            if (!requirePortalPost("/mqtt", {"mqttHost", "mqttPort", "mqttClient", "mqttUser", "mqttPass", "mqttTopic", "mqttFullTopic", "readInterval"}))
            {
                return;
            }
            String message;
            bool needsReconnect = MqttPublisher::HandlePortalPost(*manager_.server, config_, store_, led_, log_, message);
            if (needsReconnect)
            {
                pendingReconnect_ = true;
                lastReconnectAttemptMs_ = 0;
                hasLoggedIp_ = false;
            }
            MqttPublisher::SendPortalForm(*this, message);
        });

        manager_.server->on("/osem", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /osem"));
            OpenSenseMapPublisher::SendPortalForm(*this);
        });

        manager_.server->on("/osem", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /osem"));
            if (!manager_.server)
            {
                return;
            }
            if (!requirePortalPost("/osem", {"osemBoxId", "osemApiKey", "osemRate", "osemDose"}))
            {
                return;
            }
            String message;
            OpenSenseMapPublisher::HandlePortalPost(*manager_.server, config_, store_, led_, log_, message);
            OpenSenseMapPublisher::SendPortalForm(*this, message);
        });

        manager_.server->on("/radmon", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /radmon"));
            RadmonPublisher::SendPortalForm(*this);
        });

        manager_.server->on("/radmon", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /radmon"));
            if (!manager_.server)
            {
                return;
            }
            if (!requirePortalPost("/radmon", {"radmonUser", "radmonPass"}))
            {
                return;
            }
            String message;
            RadmonPublisher::HandlePortalPost(*manager_.server, config_, store_, led_, log_, message);
            RadmonPublisher::SendPortalForm(*this, message);
        });

        manager_.server->on("/openradiation", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /openradiation"));
            sendOpenRadiationForm();
        });

        manager_.server->on("/openradiation", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /openradiation"));
            if (!requirePortalPost("/openradiation", {"orDeviceId", "orApiKey", "orUserId", "orUserPwd", "orLatitude", "orLongitude", "orAltitude", "orAccuracy", "orMeasurementEnvironment", "orMeasurementHeight"}))
            {
                return;
            }
            handleOpenRadiationPost();
        });

        manager_.server->on("/openradiation/dry-run", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /openradiation/dry-run"));
            handleOpenRadiationDryRun();
        });

        manager_.server->on("/openradiation/latest", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /openradiation/latest"));
            handleOpenRadiationLatest();
        });

        manager_.server->on("/gmc", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /gmc"));
            GmcMapPublisher::SendPortalForm(*this);
        });

        manager_.server->on("/gmc", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /gmc"));
            if (!manager_.server)
            {
                return;
            }
            if (!requirePortalPost("/gmc", {"gmcAccount", "gmcDevice"}))
            {
                return;
            }
            String message;
            GmcMapPublisher::HandlePortalPost(*manager_.server, config_, store_, led_, log_, message);
            GmcMapPublisher::SendPortalForm(*this, message);
        });

        manager_.server->on("/safecast", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /safecast"));
            sendSafecastForm(config_);
        });

        manager_.server->on("/safecast", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /safecast"));
            if (!requirePortalPost("/safecast", {"safecastAction", "safecastApiBaseUrl", "safecastCustomApiBaseUrl", "safecastApiKey", "safecastDeviceId", "safecastLatitude", "safecastLongitude", "safecastHeightCm", "safecastLocationName", "safecastUnit", "safecastUploadIntervalSeconds"}))
            {
                return;
            }
            handleSafecastPost();
        });

        manager_.server->on("/metrics", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /metrics"));
            deviceInfoPage_.handlePrometheus(&manager_);
        });

        manager_.server->on("/device", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /device"));
            TemplateReplacements vars;
            appendCommonTemplateVars(vars);
            sendTemplate("/portal/device-info.html", vars);
        });

        manager_.server->on("/device.json", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /device.json"));
            deviceInfoPage_.handleJson(&manager_);
        });

        manager_.server->on("/bridge", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /bridge"));
            TemplateReplacements vars;
            appendCommonTemplateVars(vars);
            sendTemplate("/portal/bridge-info.html", vars);
        });

        manager_.server->on("/bridge.json", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /bridge.json"));
            bridgeInfoPage_.handleJson(&manager_);
        });

        manager_.server->on("/usb-recovery", HTTP_GET, [this]() {
            sendUsbRecoveryForm();
        });
        manager_.server->on("/usb-recovery", HTTP_POST, [this]() {
            if (!requirePortalPost("/usb-recovery", {"timeoutMinutes"}))
            {
                return;
            }
            handleUsbRecoveryPost();
        });

        manager_.server->on("/logs", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /logs"));
            TemplateReplacements vars;
            appendCommonTemplateVars(vars);
            sendTemplate("/portal/logs.html", vars);
        });

        manager_.server->on("/diagnostics/safecast.json", HTTP_GET, [this]() {
            if (!safecastPublisher_)
            {
                sendJson(503, "{\"error\":\"Safecast unavailable\"}");
                return;
            }
            const auto samples = safecastPublisher_->sampleSnapshot();
            JsonDocument doc;
            doc["collecting"] = samples.collecting;
            doc["doseUnit"] = samples.doseUnit;
            doc["samples"] = static_cast<uint32_t>(samples.count);
            doc["capacity"] = static_cast<uint32_t>(SafecastSampleBuffer::kCapacity);
            doc["capacityDrops"] = samples.capacityDrops;
            doc["hasLatestCpm"] = samples.hasCpm;
            doc["hasLatestDose"] = samples.hasDose;
            doc["historyUsesHeap"] = false;
            char hash[65];
            const auto *desc = esp_ota_get_app_description();
            const char hex[] = "0123456789abcdef";
            for (size_t n = 0; n < 32; ++n)
            {
                hash[n * 2] = hex[desc->app_elf_sha256[n] >> 4];
                hash[n * 2 + 1] = hex[desc->app_elf_sha256[n] & 15];
            }
            hash[64] = 0;
            doc["elfSha256"] = hash;
            String body;
            serializeJson(doc, body);
            sendJson(200, body);
        });

        manager_.server->on("/diagnostics/crash.json", HTTP_GET, [this]() {
            manager_.server->sendHeader("Cache-Control", "no-store");
            manager_.server->send(200, "application/json", BridgePanicRecorder::json());
        });

        manager_.server->on("/logs.json", HTTP_GET, [this]() {
            handleLogsJson();
        });

        manager_.server->on("/backup", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /backup"));
            sendConfigBackupPage();
        });

        manager_.server->on("/backup.json", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /backup.json"));
            handleConfigDownload();
        });

        manager_.server->on("/backup/restore", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /backup/restore"));
            if (!requirePortalPost("/backup/restore", {"configJson"}))
            {
                return;
            }
            handleConfigRestore();
        });

        manager_.server->on("/ota", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /ota"));
            sendOtaPage();
        });

        manager_.server->on("/ota/status", HTTP_GET, [this]() {
            log_.println(F("HTTP GET /ota/status"));
            handleOtaStatus();
        });

        manager_.server->on("/ota/fetch", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /ota/fetch"));
            if (!requirePortalPost("/ota/fetch", {}, true))
            {
                return;
            }
            handleOtaFetch();
        });

        manager_.server->on("/ota/upload/begin", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /ota/upload/begin"));
            if (!requirePortalPost("/ota/upload/begin", {"plain"}, true))
            {
                return;
            }
            handleOtaUploadBegin();
        });

        manager_.server->on("/ota/upload/part/begin", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /ota/upload/part/begin"));
            if (!requirePortalPost("/ota/upload/part/begin", {"path", "offset", "size"}, true))
            {
                return;
            }
            handleOtaUploadPartBegin();
        });

        manager_.server->on("/ota/upload/part/chunk", HTTP_POST, [this]() {
            // No request log line here: the browser posts many chunks per part.
            if (!requirePortalPost("/ota/upload/part/chunk", {"plain"}, true))
            {
                return;
            }
            handleOtaUploadPartChunk();
        });

        manager_.server->on("/ota/upload/part/finish", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /ota/upload/part/finish"));
            if (!requirePortalPost("/ota/upload/part/finish", {"path"}, true))
            {
                return;
            }
            handleOtaUploadPartFinish();
        });

        manager_.server->on("/ota/upload/finish", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /ota/upload/finish"));
            if (!requirePortalPost("/ota/upload/finish", {}, true))
            {
                return;
            }
            handleOtaUploadFinish();
        });

        manager_.server->on("/ota/cancel", HTTP_POST, [this]() {
            log_.println(F("HTTP POST /ota/cancel"));
            if (!requirePortalPost("/ota/cancel", {}, true))
            {
                return;
            }
            handleOtaCancel();
        });

        // HTTP_ANY, not HTTP_POST: this registration must shadow WiFiManager's own CSRF-less "/restart"
        // handler for every method (see PortalRestartPolicy.h). Only a CSRF-checked POST reboots.
        manager_.server->on("/restart", HTTP_ANY, [this]() {
            const bool isPost = manager_.server->method() == HTTP_POST;
            log_.println(isPost ? F("HTTP POST /restart") : F("HTTP non-POST /restart"));
            // requirePortalPost() sends its own 400/403/409 response, so run it only for POST requests.
            const bool postAccepted = isPost && requirePortalPost("/restart", {});
            const bool detectorUpdateBlocks = radProUpdater_ && radProUpdater_->blocksBridgeUpdate();
            switch (PortalRestartPolicy::decide(isPost, postAccepted, detectorUpdateBlocks))
            {
            case PortalRestartPolicy::Decision::RejectMethod:
            {
                log_.println(F("Rejected /restart: only POST with a CSRF token restarts the bridge."));
                manager_.server->sendHeader("Allow", "POST");
                manager_.server->send(405, "text/plain", "Use POST to restart the bridge.\n");
                return;
            }
            case PortalRestartPolicy::Decision::RejectedPost:
            {
                return;
            }
            case PortalRestartPolicy::Decision::RejectDetectorUpdate:
            {
                rejectPortalPost("/restart", 409, F("Finish or cancel the detector update first."), false);
                return;
            }
            case PortalRestartPolicy::Decision::Restart:
            {
                break;
            }
            }
            manager_.server->send(200, "text/plain", "Restarting...\n");
            log_.println(F("Restart requested from Wi-Fi portal."));
            delay(200); // let the TCP stack send the response before the reboot
            ESP.restart();
        });

        manager_.server->onNotFound([this]() {
            if (!manager_.server)
            {
                return;
            }
            log_.print(F("Portal request not found: "));
            log_.print(manager_.server->uri());
            log_.print(F(" (method "));
            log_.print(manager_.server->method());
            log_.println(F(")"));
            manager_.handleNotFound();
        }); });

    log_.println(F("Custom Wi-Fi portal routes registered."));
    paramsAttached_ = true;
}

void WiFiPortalService::handleLogsJson()
{
    if (!manager_.server)
    {
        return;
    }

    uint32_t afterId = 0;
    if (manager_.server->hasArg("after"))
    {
        afterId = static_cast<uint32_t>(strtoul(manager_.server->arg("after").c_str(), nullptr, 10));
    }

    std::vector<DebugLogEntry> entries;
    log_.copyEntries(entries);
    const auto window = LogCursorWindow::select(entries, afterId);

    JsonDocument doc;
    JsonArray lines = doc["lines"].to<JsonArray>();
    for (size_t i = window.startIndex; i < entries.size(); ++i)
    {
        const auto &entry = entries[i];
        lines.add(entry.text);
        if (doc.overflowed())
        {
            break;
        }
    }
    doc["count"] = static_cast<uint32_t>(entries.size());
    doc["returnedCount"] = static_cast<uint32_t>(lines.size());
    doc["oldest"] = window.oldestId;
    doc["latest"] = log_.latestId();
    doc["reset"] = window.reset;

    String body;
    serializeJson(doc, body);
    manager_.server->send(200, "application/json", body);
}
