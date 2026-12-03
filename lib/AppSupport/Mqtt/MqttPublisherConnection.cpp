// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// MqttPublisher broker session: connect with Last Will, availability
// announcements and disconnect.

#include "MqttPublisher.h"
#include "Mqtt/MqttAvailability.h"
#include "Mqtt/MqttFaultPolicy.h"
#include "Runtime/StallRecorder.h"

void MqttPublisher::disconnectWithAvailability()
{
    if (!mqtt_client_.connected())
    {
        return;
    }
    if (mqtt_client_.publish(connectedAvailabilityTopic_.c_str(), "offline", true))
    {
        mqtt_client_.disconnect();
    }
    else
    {
        wifi_client_.stop(); // Keep the broker's Last Will active if publishing failed.
    }
}

bool MqttPublisher::publishDetectorPresence()
{
    if (!detectorPresenceDirty_)
    {
        return true;
    }
    if (!mqtt_client_.connected())
    {
        return false;
    }

    // 0 means "no attempt yet". Unsigned subtraction keeps the 1000 ms retry
    // spacing correct across the millis() wraparound.
    const unsigned long now = millis();
    if (lastDetectorPresenceAttempt_ != 0 && now - lastDetectorPresenceAttempt_ < 1000)
    {
        return false;
    }
    lastDetectorPresenceAttempt_ = now;

    const String topic = MqttAvailability::detectorTopic(topicTemplate_, fullTopicTemplate_, bridgeId_);
    const String payload = MqttAvailability::detectorPayload(detectorAttached_, deviceSlug_);
    if (!mqtt_client_.publish(topic.c_str(), payload.c_str(), true))
    {
        log_.println("MQTT detector presence publish failed; retrying.");
        return false;
    }
    detectorPresenceDirty_ = false;
    return true;
}

bool MqttPublisher::ensureConnected()
{
    if (!configValid_ || currentHost_.isEmpty())
    {
        return false;
    }

    MqttTransport::WriteFailure failure;
    if (wifi_client_.takeWriteFailure(failure))
    {
        lastReconnectAttempt_ = failure.at;
        log_.printf("MQTT socket write failed after %u ms (errno %d). Retrying in 5 s.\n",
                    unsigned(failure.elapsedMs), failure.error);
    }

    if (mqtt_client_.connected())
    {
        led_.clearFault(FaultCode::MqttUnreachable);
        led_.clearFault(FaultCode::MqttAuthFailure);
        led_.clearFault(FaultCode::MqttConnectionReset);
        return true;
    }

    if (WiFi.status() != WL_CONNECTED)
    {
        return false;
    }

    // Unsigned subtraction keeps the 5000 ms reconnect spacing correct across
    // the millis() wraparound.
    unsigned long now = millis();
    if (now - lastReconnectAttempt_ < 5000)
    {
        return false;
    }

    lastReconnectAttempt_ = now;

    const String clientId = MqttAvailability::clientId(clientIdBase_, bridgeId_);
    bool connected = false;
    const String availabilityTopic = MqttAvailability::topic(topicTemplate_, fullTopicTemplate_, bridgeId_);
    {
        StallRecorder::ScopedStage stage(StallRecorder::Stage::MqttConnect);
        // Last Will: QoS 1, retained "offline", so the broker marks the bridge
        // unavailable when the session ends without a clean DISCONNECT.
        if (currentUser_.length())
        {
            connected = mqtt_client_.connect(clientId.c_str(), currentUser_.c_str(), currentPassword_.c_str(),
                                             availabilityTopic.c_str(), 1, true, "offline");
        }
        else
        {
            connected = mqtt_client_.connect(clientId.c_str(), availabilityTopic.c_str(), 1, true, "offline");
        }
    }

    int state = mqtt_client_.state();

    if (connected)
    {
        connectedAvailabilityTopic_ = availabilityTopic;
        if (!mqtt_client_.publish(availabilityTopic.c_str(), "online", true))
        {
            wifi_client_.stop();
            log_.println("MQTT online announcement failed; reconnecting later.");
            return false;
        }
        log_.println("MQTT connected.");
        // Name the attached detector before discovery so Home Assistant can
        // tell current entities from those of earlier detectors right away.
        detectorPresenceDirty_ = true;
        lastDetectorPresenceAttempt_ = 0;
        publishDetectorPresence();
        restartDiscovery();
        markAllPending();
        bridgeVersionDirty_ = true;
        republishRetained();
        led_.clearFault(FaultCode::MqttUnreachable);
        led_.clearFault(FaultCode::MqttAuthFailure);
        led_.clearFault(FaultCode::MqttConnectionReset);
    }
    else
    {
        log_.print("MQTT connect failed: ");
        log_.println(state);
        led_.clearFault(FaultCode::MqttUnreachable);
        led_.clearFault(FaultCode::MqttAuthFailure);
        led_.clearFault(FaultCode::MqttConnectionReset);

        FaultCode fault = faultCodeForMqttConnectState(state);
        if (fault != FaultCode::None)
        {
            led_.activateFault(fault);
        }
    }

    return connected;
}
