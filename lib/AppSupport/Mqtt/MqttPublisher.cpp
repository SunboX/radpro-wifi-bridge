// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// MqttPublisher lifecycle: construction, configuration changes, the main loop
// step and the hand-over of detector command results.

#include "MqttPublisher.h"
#include "Mqtt/MqttAvailability.h"
#include "Runtime/StallRecorder.h"

const std::array<DeviceManager::CommandType, 15> MqttPublisher::kRetainedTypes_ = {
    DeviceManager::CommandType::DeviceId,
    DeviceManager::CommandType::DevicePower,
    DeviceManager::CommandType::DeviceBatteryVoltage,
    DeviceManager::CommandType::DeviceBatteryPercent,
    DeviceManager::CommandType::DeviceTime,
    DeviceManager::CommandType::DeviceTimeZone,
    DeviceManager::CommandType::DeviceSensitivity,
    DeviceManager::CommandType::TubeTime,
    DeviceManager::CommandType::TubePulseCount,
    DeviceManager::CommandType::TubeRate,
    DeviceManager::CommandType::TubeDoseRate,
    DeviceManager::CommandType::TubeDeadTime,
    DeviceManager::CommandType::TubeDeadTimeCompensation,
    DeviceManager::CommandType::TubeHVFrequency,
    DeviceManager::CommandType::TubeHVDutyCycle};

MqttPublisher::MqttPublisher(AppConfig &config, Print &log, LedController &led)
    : config_(config),
      log_(log),
      mqtt_client_(wifi_client_),
      led_(led)
{
    uint64_t mac = ESP.getEfuseMac();
    char buf[17];
    snprintf(buf, sizeof(buf), "%012llx", static_cast<unsigned long long>(mac));
    bridgeId_ = String("esp32s3-") + buf;

    for (size_t i = 0; i < retainedStates_.size(); ++i)
    {
        retainedStates_[i].type = kRetainedTypes_[i];
    }
}

void MqttPublisher::begin()
{
    // Discovery payloads carry the device block and two availability topics
    // with a detector template; with default topics the largest one needs
    // about 950 bytes including the MQTT header. 1536 bytes leave room for
    // longer portal device names and topic templates.
    mqtt_client_.setBufferSize(1536);
    mqtt_client_.setKeepAlive(MqttAvailability::kKeepAliveSeconds);
    mqtt_client_.setSocketTimeout(MqttAvailability::kSocketTimeoutSeconds);
    updateConfig();
}

void MqttPublisher::updateConfig()
{
    if (paused_)
    {
        disconnectWithAvailability();
        return;
    }

    String host = config_.mqttHost;
    host.trim();
    uint16_t port = config_.mqttPort ? config_.mqttPort : 1883;

    if (!config_.mqttEnabled || host.isEmpty())
    {
        disconnectWithAvailability();
        led_.clearFault(FaultCode::MqttUnreachable);
        led_.clearFault(FaultCode::MqttAuthFailure);
        led_.clearFault(FaultCode::MqttConnectionReset);
        if (configValid_)
        {
            log_.println("MQTT disabled; publisher idle.");
            configValid_ = false;
        }
        currentHost_ = host;
        currentPort_ = port;
        currentUser_ = config_.mqttUser;
        currentPassword_ = config_.mqttPassword;
        clientIdBase_ = config_.mqttClient;
        topicTemplate_ = config_.mqttTopic;
        fullTopicTemplate_ = config_.mqttFullTopic;
        return;
    }

    if (currentDeviceName_ != config_.deviceName)
    {
        currentDeviceName_ = config_.deviceName;
        restartDiscovery();
    }

    if (configValid_ && host == currentHost_ && port == currentPort_ &&
        config_.mqttUser == currentUser_ &&
        config_.mqttPassword == currentPassword_ &&
        config_.mqttClient == clientIdBase_ &&
        config_.mqttTopic == topicTemplate_ &&
        config_.mqttFullTopic == fullTopicTemplate_)
    {
        return;
    }

    // Announce offline on the old session/topic before replacing its settings.
    disconnectWithAvailability();
    currentHost_ = host;
    currentPort_ = port;
    currentUser_ = config_.mqttUser;
    currentPassword_ = config_.mqttPassword;
    clientIdBase_ = config_.mqttClient;
    topicTemplate_ = config_.mqttTopic;
    fullTopicTemplate_ = config_.mqttFullTopic;

    topicDirty_ = true;
    restartDiscovery();
    bridgeVersionDirty_ = true;
    markAllPending();

    if (currentHost_.length())
    {
        log_.print("MQTT config updated: host=");
        log_.print(currentHost_);
        log_.print(" port=");
        log_.println(currentPort_);
    }
    else
    {
        log_.println("MQTT config updated: host empty, MQTT disabled.");
    }

    if (currentHost_.length())
    {
        mqtt_client_.setServer(currentHost_.c_str(), currentPort_);
        configValid_ = true;
        lastReconnectAttempt_ = 0;
    }
    else
    {
        configValid_ = false;
    }
}

void MqttPublisher::loop()
{
    MqttCommandQueue::Result result;
    for (size_t i = 0; i < MqttCommandQueue::kCapacity && pendingCommands_.pop(result); ++i)
    {
        handleCommandResult(result.type, result.value);
    }

    if (paused_)
    {
        disconnectWithAvailability();
        return;
    }

    if (!config_.mqttEnabled)
    {
        return;
    }

    if (!configValid_)
    {
        return;
    }

    if (!mqtt_client_.connected())
    {
        ensureConnected();
    }

    if (mqtt_client_.connected())
    {
        {
            StallRecorder::ScopedStage stage(StallRecorder::Stage::MqttLoop);
            mqtt_client_.loop();
        }
        publishDetectorPresence();
        publishDiscovery();
        republishRetained();
    }
    StallRecorder::mqttServiceFinished(mqtt_client_.state());
}

void MqttPublisher::serviceConnection()
{
    // Network publishers may wait for responses. Keep MQTT alive without
    // reconnecting or recursively publishing another batch from that wait.
    if (!paused_ && config_.mqttEnabled)
    {
        if (mqtt_client_.connected())
        {
            StallRecorder::ScopedStage stage(StallRecorder::Stage::MqttLoop);
            mqtt_client_.loop();
        }
        StallRecorder::mqttServiceFinished(mqtt_client_.state());
    }
}

void MqttPublisher::onCommandResult(DeviceManager::CommandType type, const String &value)
{
    pendingCommands_.push(type, value);
}

void MqttPublisher::handleCommandResult(DeviceManager::CommandType type, const String &value)
{
    if (paused_)
    {
        return;
    }

    if (!config_.mqttEnabled)
    {
        return;
    }

    switch (type)
    {
    case DeviceManager::CommandType::DeviceModel:
        if (value != deviceModel_)
        {
            deviceModel_ = value;
            restartDiscovery();
        }
        return;
    case DeviceManager::CommandType::DeviceFirmware:
        if (value != deviceFirmware_)
        {
            deviceFirmware_ = value;
            restartDiscovery();
        }
        return;
    case DeviceManager::CommandType::DeviceLocale:
        deviceLocale_ = value;
        return;
    default:
        break;
    }

    if (type == DeviceManager::CommandType::DeviceId)
    {
        if (!value.length())
        {
            return;
        }
        deviceId_ = value;
        deviceSlug_ = makeSlug(value);
        detectorAttached_ = true;
        detectorPresenceDirty_ = true;
        topicDirty_ = true;
        // Discovery topics and the device identifier contain the detector ID,
        // so the bridge version entity must be sent again as well.
        restartDiscovery();
        markAllPending();
        publishCommand(type, value, true);
        return;
    }

    if (type == DeviceManager::CommandType::DevicePower)
    {
        String payload = (value == "1" ? "ON" : (value == "0" ? "OFF" : value));
        publishCommand(type, payload, true);
        return;
    }

    if (type == DeviceManager::CommandType::DeviceBatteryPercent)
    {
        publishCommand(type, value, true);
        return;
    }

    bool retain = true;
    if (type == DeviceManager::CommandType::RandomData || type == DeviceManager::CommandType::DataLog)
    {
        retain = false;
    }
    publishCommand(type, value, retain);
}

void MqttPublisher::detectorDetached()
{
    // Results queued before the disconnect belong to the unplugged detector.
    MqttCommandQueue::Result result;
    for (size_t i = 0; i < MqttCommandQueue::kCapacity && pendingCommands_.pop(result); ++i)
    {
        handleCommandResult(result.type, result.value);
    }

    if (!detectorAttached_)
    {
        return;
    }
    detectorAttached_ = false;
    detectorPresenceDirty_ = true;
    lastDetectorPresenceAttempt_ = 0;
}

void MqttPublisher::pause(bool paused)
{
    paused_ = paused;
    if (paused_)
    {
        disconnectWithAvailability();
    }
}

void MqttPublisher::setBridgeVersion(const String &version)
{
    String trimmed = version;
    trimmed.trim();
    if (bridgeVersion_ == trimmed)
    {
        return;
    }

    bridgeVersion_ = trimmed;
    bridgeVersionDirty_ = true;
    discovery_.restartVersion();
    lastDiscoveryAttempt_ = 0;

    if (mqtt_client_.connected())
    {
        publishBridgeVersion();
    }
}
