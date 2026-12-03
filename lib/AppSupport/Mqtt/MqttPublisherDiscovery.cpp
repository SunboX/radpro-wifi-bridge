// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// MqttPublisher Home Assistant discovery: entity table, discovery payloads and
// the device block.

#include "MqttPublisher.h"
#include <ArduinoJson.h>
#include "Mqtt/MqttAvailability.h"

namespace
{
/**
 * Returns the JSON document reused for every discovery payload.
 *
 * A single static document avoids a heap allocation per entity. Callers clear
 * it before use. Not thread-safe and not reentrant; only the loop task builds
 * discovery payloads.
 *
 * @return Reference to the shared document, valid for the program lifetime.
 */
JsonDocument &getDiscoveryDoc()
{
    static JsonDocument doc;
    return doc;
}
}

void MqttPublisher::publishDiscovery()
{
    if (discovery_.complete() || !configValid_ || !mqtt_client_.connected())
    {
        return;
    }

    if (!deviceId_.length())
    {
        return;
    }

    if (!discovery_.versionDone())
    {
        if (!publishVersionDiscovery())
        {
            return;
        }
        discovery_.markVersionDone();
    }

    if (topicDirty_)
    {
        refreshTopics();
    }

    if (!ensureConnected())
    {
        return;
    }

    struct DiscoveryEntry
    {
        DeviceManager::CommandType type;
        const char *component;
        const char *objectId;
        const char *name;
        const char *unit;
        const char *deviceClass;
        const char *stateClass;
        const char *payloadOn;
        const char *payloadOff;
        const char *icon;
    };

    static const DiscoveryEntry kEntities[] = {
        {DeviceManager::CommandType::DevicePower, "binary_sensor", "power", "Power", nullptr, "power", nullptr, "ON", "OFF", "mdi:power-plug"},
        {DeviceManager::CommandType::DeviceBatteryVoltage, "sensor", "battery_voltage", "Battery Voltage", "V", "voltage", "measurement", nullptr, nullptr, "mdi:flash"},
        {DeviceManager::CommandType::DeviceBatteryPercent, "sensor", "battery", "Battery", "%", "battery", "measurement", nullptr, nullptr, "mdi:battery"},
        {DeviceManager::CommandType::TubeRate, "sensor", "tube_rate", "Tube Rate", "cpm", nullptr, "measurement", nullptr, nullptr, "mdi:chart-line"},
        {DeviceManager::CommandType::TubeDoseRate, "sensor", "tube_dose_rate", "Dose Rate", "µSv/h", nullptr, "measurement", nullptr, nullptr, "mdi:radioactive"},
        {DeviceManager::CommandType::TubePulseCount, "sensor", "tube_pulse_count", "Tube Pulse Count", nullptr, nullptr, "total_increasing", nullptr, nullptr, "mdi:pulse"},
        {DeviceManager::CommandType::DeviceSensitivity, "sensor", "tube_sensitivity", "Tube Sensitivity", "cpm/µSv/h", nullptr, nullptr, nullptr, nullptr, "mdi:tune-vertical"},
        {DeviceManager::CommandType::TubeDeadTime, "sensor", "tube_dead_time", "Tube Dead Time", "s", nullptr, nullptr, nullptr, nullptr, "mdi:timer-outline"},
        {DeviceManager::CommandType::TubeHVFrequency, "sensor", "tube_hv_frequency", "Tube HV Frequency", "Hz", "frequency", "measurement", nullptr, nullptr, "mdi:waveform"},
        {DeviceManager::CommandType::TubeHVDutyCycle, "sensor", "tube_hv_duty_cycle", "Tube HV Duty Cycle", nullptr, nullptr, nullptr, nullptr, nullptr, "mdi:sine-wave"}};

    const size_t entityCount = sizeof(kEntities) / sizeof(kEntities[0]);
    const size_t next = discovery_.nextEntity(entityCount);
    if (next >= entityCount)
    {
        discovery_.finishIfDone(entityCount);
        return;
    }

    // One entity per second keeps each loop() short. 0 means "no attempt yet".
    unsigned long now = millis();
    if (lastDiscoveryAttempt_ != 0 && now - lastDiscoveryAttempt_ < 1000)
    {
        return;
    }
    lastDiscoveryAttempt_ = now;

    const auto &entry = kEntities[next];
    if (publishDiscoveryEntity(entry.type,
                               entry.component,
                               entry.objectId,
                               entry.name,
                               entry.unit,
                               entry.deviceClass,
                               entry.stateClass,
                               entry.payloadOn,
                               entry.payloadOff,
                               entry.icon))
    {
        discovery_.advance(entityCount);
    }
}

void MqttPublisher::restartDiscovery()
{
    discovery_.restart();
    lastDiscoveryAttempt_ = 0;
}

bool MqttPublisher::publishDiscoveryEntity(DeviceManager::CommandType type,
                                           const char *component,
                                           const char *objectId,
                                           const char *name,
                                           const char *unit,
                                           const char *deviceClass,
                                           const char *stateClass,
                                           const char *payloadOn,
                                           const char *payloadOff,
                                           const char *icon,
                                           const char *entityCategory,
                                           const char *leafOverride)
{
    String leaf = (leafOverride && *leafOverride) ? String(leafOverride) : commandLeaf(type);
    if (!leaf.length())
    {
        return true;
    }

    String stateTopic = buildTopic(leaf);
    if (!stateTopic.length())
    {
        return false;
    }

    String deviceIdSlug = sanitizedDeviceId();
    String discoveryTopic = String("homeassistant/") + component + "/" + deviceIdSlug + "/" + objectId + "/config";
    String objectUid = deviceIdSlug + "_" + objectId;

    String deviceName = deviceNameForDiscovery();
    String fullName;
    if (name && *name)
    {
        fullName = name;
    }
    else
    {
        fullName = deviceName;
    }

    JsonDocument &doc = getDiscoveryDoc();
    doc.clear();
    doc["name"] = fullName;
    doc["state_topic"] = stateTopic;
    doc["unique_id"] = objectUid;
    // Entities of a detector that is no longer attached become unavailable
    // instead of showing its last retained readings while the bridge is online.
    MqttAvailability::appendDiscovery(doc,
                                      MqttAvailability::topic(topicTemplate_, fullTopicTemplate_, bridgeId_),
                                      MqttAvailability::detectorTopic(topicTemplate_, fullTopicTemplate_, bridgeId_),
                                      deviceIdSlug);
    String deviceNameSlug = makeSlug(deviceName);
    String objectIdField;
    if (deviceNameSlug.length())
    {
        objectIdField = deviceNameSlug;
        objectIdField += "_";
        objectIdField += objectId;
    }
    else
    {
        objectIdField = objectUid;
    }
    // Entity IDs require a domain and underscores instead of MQTT slug hyphens.
    objectIdField.replace('-', '_');
    doc["default_entity_id"] = String(component) + "." + objectIdField;
    if (unit && *unit)
    {
        doc["unit_of_measurement"] = unit;
    }
    if (deviceClass && *deviceClass)
    {
        doc["device_class"] = deviceClass;
    }
    if (stateClass && *stateClass)
    {
        doc["state_class"] = stateClass;
    }
    if (icon && *icon)
    {
        doc["icon"] = icon;
    }
    if (payloadOn && *payloadOn)
    {
        doc["payload_on"] = payloadOn;
        if (payloadOff && *payloadOff)
        {
            doc["payload_off"] = payloadOff;
        }
    }
    if (entityCategory && *entityCategory)
    {
        doc["entity_category"] = entityCategory;
    }

    String identifier = String("radpro-") + deviceIdSlug;
    JsonObject device = doc["device"].to<JsonObject>();
    JsonArray identifiers = device["identifiers"].to<JsonArray>();
    identifiers.add(identifier);
    const String manufacturer = MqttDiscoveryDevice::manufacturer(deviceModel_);
    if (manufacturer.length())
    {
        device["manufacturer"] = manufacturer;
    }
    device["model"] = deviceModelForDiscovery();
    device["name"] = deviceNameForDiscovery();
    if (deviceFirmware_.length())
    {
        device["sw_version"] = deviceFirmware_;
    }

    // The 16 extra bytes leave headroom for the MQTT fixed header, the
    // remaining-length field and the topic length prefix.
    const size_t payloadLen = measureJson(doc);
    size_t neededLen = discoveryTopic.length() + payloadLen + 16;
    if (neededLen > mqtt_client_.getBufferSize())
    {
        log_.print("MQTT discovery payload too large for ");
        log_.println(discoveryTopic);
        log_.print("Required bytes: ");
        log_.println(neededLen);
        log_.print("Buffer size: ");
        log_.println(mqtt_client_.getBufferSize());
        led_.activateFault(FaultCode::MqttDiscoveryTooLarge);
        return false;
    }

    if (!mqtt_client_.beginPublish(discoveryTopic.c_str(), payloadLen, true))
    {
        log_.print("MQTT discovery publish begin failed for ");
        log_.println(discoveryTopic);
        return false;
    }

    serializeJson(doc, mqtt_client_);
    bool ok = mqtt_client_.endPublish();
    if (!ok)
    {
        log_.print("MQTT discovery publish failed for ");
        log_.println(discoveryTopic);
    }
    else
    {
        led_.clearFault(FaultCode::MqttDiscoveryTooLarge);
    }
    return ok;
}

bool MqttPublisher::publishVersionDiscovery()
{
    if (!bridgeVersion_.length())
    {
        return true;
    }

    return publishDiscoveryEntity(DeviceManager::CommandType::DeviceId,
                                  "sensor",
                                  "bridge_version",
                                  "Bridge Firmware Version",
                                  nullptr,
                                  nullptr,
                                  nullptr,
                                  nullptr,
                                  nullptr,
                                  "mdi:chip",
                                  "diagnostic",
                                  "bridgeVersion");
}

String MqttPublisher::deviceNameForDiscovery() const
{
    return MqttDiscoveryDevice::name(config_.deviceName, deviceModel_, deviceId_);
}

String MqttPublisher::deviceModelForDiscovery() const
{
    return MqttDiscoveryDevice::model(deviceModel_);
}
