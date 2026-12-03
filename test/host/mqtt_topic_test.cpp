// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include "Mqtt/MqttTopic.h"

namespace
{
/** Empty and whitespace-only templates fall back to the documented default. */
void testDefaultTemplate()
{
    assert(MqttTopic::effectiveTemplate("") == "radpro/%deviceid%");
    assert(MqttTopic::effectiveTemplate("   ") == "radpro/%deviceid%");
    assert(MqttTopic::effectiveTemplate(" lab/counter ") == "lab/counter");
}

/** Only templates with an ID placeholder wait for the detector ID. */
void testDetectorIdPlaceholderDetection()
{
    assert(MqttTopic::needsDetectorId(""));
    assert(MqttTopic::needsDetectorId("radpro/%deviceid%"));
    assert(MqttTopic::needsDetectorId("home/%DeviceId%/geiger"));
    assert(!MqttTopic::needsDetectorId("radpro/fixed"));
    assert(!MqttTopic::needsDetectorId("radpro/%deviceID%")); // Not a placeholder.
}

/** Both placeholders resolve to the given ID and trailing slashes are dropped. */
void testBaseResolution()
{
    assert(MqttTopic::resolveBase("", "detector-1") == "radpro/detector-1");
    assert(MqttTopic::resolveBase(" radpro/%deviceid%/// ", "detector-1") == "radpro/detector-1");
    assert(MqttTopic::resolveBase("a/%DeviceId%/b/%deviceid%", "x") == "a/x/b/x");
    assert(MqttTopic::resolveBase("radpro/fixed/", "x") == "radpro/fixed");
}

/**
 * Reads a repository file.
 *
 * @param path Path relative to the repository root.
 * @return File contents. Asserts when the file cannot be opened.
 */
std::string readSource(const char *path)
{
    std::ifstream file(path);
    assert(file.good());
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

/**
 * Telemetry must never reach a provisional topic: publish() and
 * republishRetained() check topicsReady() before they build a topic, and the
 * check depends on the detector ID, not on the bridge ID fallback.
 */
void testPublisherDefersUntilDetectorIdIsKnown()
{
    const std::string topics = readSource("lib/AppSupport/Mqtt/MqttPublisherTopics.cpp");
    const size_t ready = topics.find("bool MqttPublisher::topicsReady() const");
    assert(ready != std::string::npos);
    const size_t readyBody = topics.find("deviceSlug_.length() || !MqttTopic::needsDetectorId(topicTemplate_)", ready);
    assert(readyBody != std::string::npos);

    const std::string source = readSource("lib/AppSupport/Mqtt/MqttPublisherPublish.cpp");

    const size_t publish = source.find("bool MqttPublisher::publish(const String &leaf");
    assert(publish != std::string::npos);
    const size_t publishGate = source.find("if (!topicsReady())", publish);
    const size_t publishTopic = source.find("buildTopic(leaf)", publish);
    assert(publishGate != std::string::npos && publishTopic != std::string::npos);
    assert(publishGate < publishTopic);

    const size_t republish = source.find("void MqttPublisher::republishRetained()");
    assert(republish != std::string::npos);
    const size_t republishGate = source.find("if (!topicsReady())", republish);
    const size_t republishTopic = source.find("buildTopic(leaf)", republish);
    assert(republishGate != std::string::npos && republishTopic != std::string::npos);
    assert(republishGate < republishTopic);
}
} // namespace

/** Runs the MQTT topic policy tests. */
int main()
{
    testDefaultTemplate();
    testDetectorIdPlaceholderDetection();
    testBaseResolution();
    testPublisherDefersUntilDetectorIdIsKnown();
    std::cout << "MQTT topic tests passed\n";
    return 0;
}
