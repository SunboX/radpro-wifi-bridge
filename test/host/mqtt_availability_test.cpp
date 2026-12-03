// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include "Mqtt/MqttAvailability.h"

/**
 * Verifies MqttAvailability: the MQTT client ID appends the bridge ID to the configured or default prefix
 * without duplicating it, the availability topic expands placeholders case-insensitively and normalizes
 * whitespace and slashes, the detector topic names only an attached detector, and Home Assistant discovery
 * requires both the bridge and the matching detector to be available without losing existing fields.
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    const String bridgeId = "esp32s3-aabbccddeeff";
    assert(MqttAvailability::clientId("", bridgeId) == "radpro-bridge-esp32s3-aabbccddeeff");
    assert(MqttAvailability::clientId("lab", bridgeId) == "lab-esp32s3-aabbccddeeff");
    assert(MqttAvailability::clientId("lab-esp32s3-aabbccddeeff", bridgeId) == "lab-esp32s3-aabbccddeeff");
    assert(MqttAvailability::clientId("lab", "esp32s3-001122334455") == "lab-esp32s3-001122334455");
    const String defaultTopic = MqttAvailability::topic("", "", bridgeId);
    assert(defaultTopic == "stat/radpro/esp32s3-aabbccddeeff/availability");
    assert(MqttAvailability::topic(" radpro/%deviceid%/// ", "%prefix%/%topic%/", bridgeId) == defaultTopic);
    assert(MqttAvailability::topic("counter/%DeviceId%", "home/%topic%/%prefix%", bridgeId) ==
           "home/counter/esp32s3-aabbccddeeff/stat/availability");
    const String detectorTopic = MqttAvailability::detectorTopic("", "", bridgeId);
    assert(detectorTopic == "stat/radpro/esp32s3-aabbccddeeff/detector");
    assert(MqttAvailability::detectorTopic("counter/%DeviceId%", "home/%topic%/%prefix%", bridgeId) ==
           "home/counter/esp32s3-aabbccddeeff/stat/detector");

    // Only an attached detector with a known ID is named; everything else is the marker.
    const String slug = "0123456789abcdef01234567";
    assert(MqttAvailability::detectorPayload(true, slug) == slug);
    assert(MqttAvailability::detectorPayload(false, slug) == MqttAvailability::kNoDetectorPayload);
    assert(MqttAvailability::detectorPayload(true, "") == MqttAvailability::kNoDetectorPayload);
    assert(String(MqttAvailability::kNoDetectorPayload).length() > 0);

    assert(MqttAvailability::detectorValueTemplate(slug) ==
           "{{ 'online' if value == '0123456789abcdef01234567' else 'offline' }}");

    JsonDocument doc;
    doc["unique_id"] = "radpro_detector_tube_rate";
    doc["state_topic"] = "stat/radpro/detector/tubeRate";
    MqttAvailability::appendDiscovery(doc, defaultTopic, detectorTopic, slug);
    // Home Assistant rejects availability_topic combined with an availability list.
    assert(doc["availability_topic"].isNull());
    assert(doc["availability_mode"].as<std::string>() == "all");
    JsonArray availability = doc["availability"].as<JsonArray>();
    assert(availability.size() == 2);
    assert(availability[0]["topic"].as<std::string>() == std::string(defaultTopic));
    assert(availability[0]["payload_available"].as<std::string>() == "online");
    assert(availability[0]["payload_not_available"].as<std::string>() == "offline");
    assert(availability[1]["topic"].as<std::string>() == std::string(detectorTopic));
    assert(availability[1]["value_template"].as<std::string>() ==
           std::string(MqttAvailability::detectorValueTemplate(slug)));
    assert(doc["unique_id"].as<std::string>() == "radpro_detector_tube_rate");
    assert(doc["state_topic"].as<std::string>() == "stat/radpro/detector/tubeRate");
    std::cout << "MQTT availability topic and discovery tests passed\n";
}
