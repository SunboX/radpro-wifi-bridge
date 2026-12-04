// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// MqttPublisher topic construction: topic templates, state topic leaves and
// device slugs. No I/O.

#include "MqttPublisher.h"
#include <ctype.h>
#include "Mqtt/MqttTopic.h"

void MqttPublisher::refreshTopics()
{
    topicBase_ = MqttTopic::resolveBase(topicTemplate_, sanitizedDeviceId());

    fullTopicPattern_ = fullTopicTemplate_.length() ? fullTopicTemplate_ : String("%prefix%/%topic%/");
    if (!fullTopicPattern_.length())
    {
        fullTopicPattern_ = "%prefix%/%topic%/";
    }

    topicDirty_ = false;
}

String MqttPublisher::buildTopic(const String &leaf) const
{
    String pattern = fullTopicPattern_.length() ? fullTopicPattern_ : String("%prefix%/%topic%/");
    String topic = topicBase_.length() ? topicBase_ : "radpro/" + sanitizedDeviceId();

    String result = pattern;
    result.replace("%prefix%", "stat");
    result.replace("%topic%", topic);
    if (!result.endsWith("/"))
    {
        result += '/';
    }

    String out = result;
    out += leaf;
    return out;
}

String MqttPublisher::makeSlug(const String &raw) const
{
    String slug;
    slug.reserve(raw.length());
    for (size_t i = 0; i < raw.length(); ++i)
    {
        char c = raw[i];
        if (isalnum(static_cast<unsigned char>(c)))
        {
            slug += static_cast<char>(tolower(static_cast<unsigned char>(c)));
        }
        else if (c == '-' || c == '_')
        {
            slug += c;
        }
        else if (isspace(static_cast<unsigned char>(c)) || c == ':' || c == '.' || c == '/')
        {
            if (!slug.endsWith("-"))
            {
                slug += '-';
            }
        }
    }
    while (slug.endsWith("-"))
    {
        slug.remove(slug.length() - 1);
    }
    if (!slug.length())
    {
        slug = bridgeId_;
    }
    return slug;
}

bool MqttPublisher::topicsReady() const
{
    // A template with the detector ID placeholder only resolves once the
    // detector has answered `GET deviceId`. Until then the bridge ID would
    // stand in, and readings would move to another topic when the ID arrives.
    return deviceSlug_.length() || !MqttTopic::needsDetectorId(topicTemplate_);
}

String MqttPublisher::sanitizedDeviceId() const
{
    if (deviceSlug_.length())
    {
        return deviceSlug_;
    }
    return bridgeId_;
}
