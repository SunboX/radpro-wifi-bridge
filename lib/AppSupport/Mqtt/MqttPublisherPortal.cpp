// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// MqttPublisher portal page: renders and stores the `/mqtt` settings form.

#include "MqttPublisher.h"
#include <ArduinoJson.h>
#include "ConfigPortal/PortalSecurity.h"
#include "ConfigPortal/WiFiPortalService.h"
#include <WebServer.h>
#include <vector>

bool MqttPublisher::HandlePortalPost(WebServer &server,
                                     AppConfig &config,
                                     AppConfigStore &store,
                                     LedController &led,
                                     Print &log,
                                     String &message)
{
    String host = server.arg("mqttHost");
    String portStr = server.arg("mqttPort");
    String client = server.arg("mqttClient");
    String user = server.arg("mqttUser");
    String pass = server.arg("mqttPass");
    String topic = server.arg("mqttTopic");
    String fullTopic = server.arg("mqttFullTopic");
    String intervalStr = server.arg("readInterval");
    bool enabled = server.hasArg("mqttEnabled") && server.arg("mqttEnabled") == "1";

    host.trim();
    client.trim();
    user.trim();
    pass.trim();
    topic.trim();
    fullTopic.trim();
    intervalStr.trim();

    bool changed = false;
    std::vector<String> changedFields;

    bool fieldChanged = UpdateStringIfChanged(config.mqttHost, host.c_str());
    PortalSecurity::appendChangedField(changedFields, "mqttHost", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.mqttClient, client.c_str());
    PortalSecurity::appendChangedField(changedFields, "mqttClient", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.mqttUser, user.c_str());
    PortalSecurity::appendChangedField(changedFields, "mqttUser", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.mqttPassword, pass.c_str());
    PortalSecurity::appendChangedField(changedFields, "mqttPassword", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.mqttTopic, topic.c_str());
    PortalSecurity::appendChangedField(changedFields, "mqttTopic", fieldChanged);
    changed |= fieldChanged;
    fieldChanged = UpdateStringIfChanged(config.mqttFullTopic, fullTopic.c_str());
    PortalSecurity::appendChangedField(changedFields, "mqttFullTopic", fieldChanged);
    changed |= fieldChanged;

    if (config.mqttEnabled != enabled)
    {
        config.mqttEnabled = enabled;
        PortalSecurity::appendChangedField(changedFields, "mqttEnabled", true);
        changed = true;
    }

    // An empty, non-numeric or out-of-range port keeps the stored port.
    uint32_t parsedPort = strtoul(portStr.c_str(), nullptr, 10);
    if (parsedPort == 0 || parsedPort > 65535)
    {
        parsedPort = config.mqttPort;
    }
    if (config.mqttPort != parsedPort)
    {
        config.mqttPort = static_cast<uint16_t>(parsedPort);
        PortalSecurity::appendChangedField(changedFields, "mqttPort", true);
        changed = true;
    }

    uint32_t newInterval = strtoul(intervalStr.c_str(), nullptr, 10);
    if (newInterval < kMinReadIntervalMs)
    {
        newInterval = kMinReadIntervalMs;
    }
    if (config.readIntervalMs != newInterval)
    {
        config.readIntervalMs = newInterval;
        PortalSecurity::appendChangedField(changedFields, "readIntervalMs", true);
        changed = true;
    }

    if (changed)
    {
        if (store.save(config))
        {
            PortalSecurity::logConfigSave(log, "/mqtt", server.client().remoteIP().toString(), changedFields);
            led.clearFault(FaultCode::NvsWriteFailure);
            message = F("Settings saved. The device will reconnect using the new MQTT configuration.");
            return true;
        }

        led.activateFault(FaultCode::NvsWriteFailure);
        PortalSecurity::logConfigSaveFailure(log, "/mqtt", server.client().remoteIP().toString(), changedFields);
        log.println("Preferences write failed; MQTT configuration not saved.");
        message = F("Failed to save settings to NVS.");
        return false;
    }

    message = F("No changes detected.");
    return false;
}

void MqttPublisher::SendPortalForm(WiFiPortalService &portal, const String &message)
{
    if (!portal.manager_.server)
    {
        return;
    }

    String notice = WiFiPortalService::htmlEscape(message);
    WiFiPortalService::TemplateReplacements vars = {
        {"{{NOTICE_CLASS}}", notice.length() ? String() : String("hidden")},
        {"{{NOTICE_TEXT}}", notice},
        {"{{MQTT_ENABLED_CHECKED}}", portal.config_.mqttEnabled ? String("checked") : String()},
        {"{{MQTT_HOST}}", WiFiPortalService::htmlEscape(portal.config_.mqttHost)},
        {"{{MQTT_PORT}}", String(portal.config_.mqttPort)},
        {"{{MQTT_CLIENT}}", WiFiPortalService::htmlEscape(portal.config_.mqttClient)},
        {"{{MQTT_USER}}", WiFiPortalService::htmlEscape(portal.config_.mqttUser)},
        {"{{MQTT_PASS}}", WiFiPortalService::htmlEscape(portal.config_.mqttPassword)},
        {"{{MQTT_TOPIC}}", WiFiPortalService::htmlEscape(portal.config_.mqttTopic)},
        {"{{MQTT_FULL_TOPIC}}", WiFiPortalService::htmlEscape(portal.config_.mqttFullTopic)},
        {"{{READ_INTERVAL_MIN}}", String(kMinReadIntervalMs)},
        {"{{READ_INTERVAL}}", String(portal.config_.readIntervalMs)}};

    portal.appendCommonTemplateVars(vars);
    portal.sendTemplate("/portal/mqtt.html", vars);
}
