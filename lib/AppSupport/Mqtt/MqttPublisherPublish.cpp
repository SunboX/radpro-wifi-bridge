// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// MqttPublisher state publishing: single publishes, retained value tracking,
// retained republishing after reconnects and the bridge version topic.

#include "MqttPublisher.h"

bool MqttPublisher::publishCommand(DeviceManager::CommandType type, const String &payload, bool retain)
{
    const char *leaf = MqttEntities::stateLeaf(type);
    if (!*leaf)
    {
        return false;
    }

    RetainedState *entry = retain ? retainedEntry(type) : nullptr;
    if (entry)
    {
        entry->payload = payload;
        entry->hasValue = true;
        entry->pending = true;
    }

    bool ok = publish(leaf, payload, retain);
    if (entry && ok)
    {
        entry->pending = false;
    }
    else if (entry && !ok)
    {
        lastRepublishAttempt_ = 0;
    }
    return ok;
}

bool MqttPublisher::publish(const String &leaf, const String &payload, bool retain)
{
    if (!config_.mqttEnabled)
    {
        if (publishCallback_)
        {
            publishCallback_(true);
        }
        return true;
    }

    if (!leaf.length())
    {
        if (publishCallback_)
        {
            publishCallback_(false);
        }
        return false;
    }

    if (!configValid_)
    {
        if (publishCallback_)
        {
            publishCallback_(false);
        }
        return false;
    }

    // Hold telemetry until its topic is final. Retained readings stay pending
    // and go out from republishRetained() once the detector ID is known. This
    // is a deferral, not a broker failure, so the publish callback is not told.
    if (!topicsReady())
    {
        return false;
    }

    if (topicDirty_)
    {
        refreshTopics();
    }

    if (WiFi.status() != WL_CONNECTED)
    {
        unsigned long now = millis();
        if (now - lastPublishWarning_ > 5000)
        {
            log_.println("MQTT publish skipped: Wi-Fi disconnected.");
            lastPublishWarning_ = now;
        }
        return false;
    }

    if (!ensureConnected())
    {
        unsigned long now = millis();
        if (now - lastPublishWarning_ > 5000)
        {
            log_.println("MQTT publish skipped: not connected.");
            lastPublishWarning_ = now;
        }
        if (publishCallback_)
        {
            publishCallback_(false);
        }
        return false;
    }

    String topic = buildTopic(leaf);
    bool ok = mqtt_client_.publish(topic.c_str(), payload.c_str(), retain);
    if (publishCallback_)
    {
        publishCallback_(ok);
    }
    return ok;
}

bool MqttPublisher::publishBridgeVersion()
{
    if (!bridgeVersionDirty_)
    {
        return true;
    }

    if (!bridgeVersion_.length())
    {
        bridgeVersionDirty_ = false;
        return true;
    }

    bool ok = publish("bridgeVersion", bridgeVersion_, true);
    if (ok)
    {
        bridgeVersionDirty_ = false;
    }
    return ok;
}

MqttPublisher::RetainedState *MqttPublisher::retainedEntry(DeviceManager::CommandType type)
{
    for (auto &state : retainedStates_)
    {
        if (state.type == type)
        {
            return &state;
        }
    }
    return nullptr;
}

void MqttPublisher::markAllPending()
{
    for (auto &state : retainedStates_)
    {
        if (state.hasValue)
        {
            state.pending = true;
        }
    }
    lastRepublishAttempt_ = 0;
    bridgeVersionDirty_ = true;
}

void MqttPublisher::republishRetained()
{
    if (!mqtt_client_.connected())
    {
        return;
    }

    // Keep readings pending until their topic no longer depends on a missing detector ID.
    if (!topicsReady())
    {
        return;
    }

    if (topicDirty_)
    {
        refreshTopics();
    }

    // 0 means "no attempt yet" and allows an immediate pass.
    unsigned long now = millis();
    if (lastRepublishAttempt_ != 0 && now - lastRepublishAttempt_ < 1000)
    {
        return;
    }
    lastRepublishAttempt_ = now;

    for (auto &state : retainedStates_)
    {
        if (!state.hasValue || !state.pending)
        {
            continue;
        }

        const char *leaf = MqttEntities::stateLeaf(state.type);
        if (!*leaf)
        {
            state.pending = false;
            continue;
        }

        String topic = buildTopic(leaf);
        bool ok = mqtt_client_.publish(topic.c_str(), state.payload.c_str(), true);
        if (ok)
        {
            state.pending = false;
        }
        else
        {
            if (publishCallback_)
            {
                publishCallback_(false);
            }
            lastRepublishAttempt_ = now; // retry later
            break;
        }
    }

    if (bridgeVersionDirty_)
    {
        publishBridgeVersion();
    }
}
