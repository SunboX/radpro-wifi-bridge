// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include "Mqtt/MqttEntities.h"

namespace
{
using Type = DeviceManager::CommandType;

/**
 * Tells whether a type is in the retained list.
 *
 * @param type Command result type.
 * @return true when MqttEntities::kRetainedTypes contains it.
 */
bool isRetained(Type type)
{
    for (Type retained : MqttEntities::kRetainedTypes)
    {
        if (retained == type)
        {
            return true;
        }
    }
    return false;
}

/**
 * Finds the discovery entity that reads a type's state topic.
 *
 * @param type Command result type.
 * @return Pointer into MqttEntities::kDiscoveryEntities, or null when none.
 */
const MqttEntities::DiscoveryEntity *entityFor(Type type)
{
    for (const auto &entity : MqttEntities::kDiscoveryEntities)
    {
        if (entity.type == type)
        {
            return &entity;
        }
    }
    return nullptr;
}

/**
 * The detector firmware has its own retained topic, so subscribers can read
 * it without parsing the discovery device block (issue #29).
 */
void testDetectorFirmwareHasRetainedTopic()
{
    assert(std::string(MqttEntities::stateLeaf(Type::DeviceFirmware)) == "deviceFirmware");
    assert(isRetained(Type::DeviceFirmware));
}

/** Home Assistant shows the detector firmware as a diagnostic text sensor. */
void testDetectorFirmwareDiscoveryEntity()
{
    const MqttEntities::DiscoveryEntity *entity = entityFor(Type::DeviceFirmware);
    assert(entity != nullptr);
    assert(std::string(entity->component) == "sensor");
    assert(std::string(entity->objectId) == "firmware_version");
    assert(std::string(entity->name) == "Detector Firmware Version");
    assert(entity->entityCategory != nullptr);
    assert(std::string(entity->entityCategory) == "diagnostic");
    // A text value: a unit or state class would make Home Assistant expect a number.
    assert(entity->unit == nullptr);
    assert(entity->stateClass == nullptr);
    assert(entity->deviceClass == nullptr);
}

/** Existing leaves are a public interface and stay unchanged. */
void testExistingLeavesUnchanged()
{
    assert(std::string(MqttEntities::stateLeaf(Type::DeviceId)) == "deviceId");
    assert(std::string(MqttEntities::stateLeaf(Type::DevicePower)) == "devicePower");
    assert(std::string(MqttEntities::stateLeaf(Type::DeviceBatteryVoltage)) == "deviceBatteryVoltage");
    assert(std::string(MqttEntities::stateLeaf(Type::DeviceBatteryPercent)) == "deviceBatteryPercent");
    assert(std::string(MqttEntities::stateLeaf(Type::DeviceTime)) == "deviceTime");
    assert(std::string(MqttEntities::stateLeaf(Type::DeviceTimeZone)) == "deviceTimeZone");
    assert(std::string(MqttEntities::stateLeaf(Type::DeviceSensitivity)) == "tubeSensitivity");
    assert(std::string(MqttEntities::stateLeaf(Type::TubeTime)) == "tubeLifetime");
    assert(std::string(MqttEntities::stateLeaf(Type::TubePulseCount)) == "tubePulseCount");
    assert(std::string(MqttEntities::stateLeaf(Type::TubeRate)) == "tubeRate");
    assert(std::string(MqttEntities::stateLeaf(Type::TubeDoseRate)) == "tubeDoseRate");
    assert(std::string(MqttEntities::stateLeaf(Type::TubeDeadTime)) == "tubeDeadTime");
    assert(std::string(MqttEntities::stateLeaf(Type::TubeDeadTimeCompensation)) == "tubeDeadTimeCompensation");
    assert(std::string(MqttEntities::stateLeaf(Type::TubeHVFrequency)) == "tubeHvFrequency");
    assert(std::string(MqttEntities::stateLeaf(Type::TubeHVDutyCycle)) == "tubeHvDutyCycle");
    assert(std::string(MqttEntities::stateLeaf(Type::RandomData)) == "randomData");
    assert(std::string(MqttEntities::stateLeaf(Type::DataLog)) == "dataLog");
}

/** Model and locale only feed the device block; they get no topic. */
void testResultsWithoutTopic()
{
    assert(*MqttEntities::stateLeaf(Type::DeviceModel) == '\0');
    assert(*MqttEntities::stateLeaf(Type::DeviceLocale) == '\0');
    assert(*MqttEntities::stateLeaf(Type::Generic) == '\0');
    assert(*MqttEntities::stateLeaf(static_cast<Type>(250)) == '\0');
}

/** Every leaf is unique, so no two results overwrite each other's topic. */
void testLeavesAreUnique()
{
    std::set<std::string> leaves;
    size_t withLeaf = 0;
    for (int raw = 0; raw <= static_cast<int>(Type::Generic); ++raw)
    {
        const char *leaf = MqttEntities::stateLeaf(static_cast<Type>(raw));
        assert(leaf != nullptr);
        if (*leaf)
        {
            leaves.insert(leaf);
            ++withLeaf;
        }
    }
    assert(leaves.size() == withLeaf);
    // `bridgeVersion` is published by the bridge itself on the same topic base.
    assert(leaves.count("bridgeVersion") == 0);
}

/** Retained results are state with a topic; events are not retained. */
void testRetainedTypes()
{
    std::set<int> seen;
    for (Type type : MqttEntities::kRetainedTypes)
    {
        assert(*MqttEntities::stateLeaf(type) != '\0');
        assert(seen.insert(static_cast<int>(type)).second);
    }
    assert(!isRetained(Type::RandomData));
    assert(!isRetained(Type::DataLog));
    assert(!isRetained(Type::DeviceModel));
    assert(!isRetained(Type::DeviceLocale));
}

/** Every entity reads a retained topic and has a unique object ID. */
void testDiscoveryEntities()
{
    std::set<std::string> objectIds;
    for (const auto &entity : MqttEntities::kDiscoveryEntities)
    {
        assert(entity.component != nullptr && *entity.component);
        assert(entity.objectId != nullptr && *entity.objectId);
        assert(entity.name != nullptr && *entity.name);
        assert(*MqttEntities::stateLeaf(entity.type) != '\0');
        assert(isRetained(entity.type));
        assert(objectIds.insert(entity.objectId).second);
        // The bridge version entity uses this object ID.
        assert(std::string(entity.objectId) != "bridge_version");
    }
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
 * The publisher forwards the firmware result to its topic instead of only
 * caching it for the device block, and passes the entity category on.
 */
void testPublisherUsesEntityTables()
{
    const std::string publisher = readSource("lib/AppSupport/Mqtt/MqttPublisher.cpp");
    const size_t firmwareCase = publisher.find("case DeviceManager::CommandType::DeviceFirmware:");
    assert(firmwareCase != std::string::npos);
    const size_t nextCase = publisher.find("case ", firmwareCase + 1);
    const size_t publish = publisher.find("publishCommand(type, value, true);", firmwareCase);
    assert(publish != std::string::npos && publish < nextCase);
    assert(publisher.find("MqttEntities::kRetainedTypes") != std::string::npos);

    const std::string discovery = readSource("lib/AppSupport/Mqtt/MqttPublisherDiscovery.cpp");
    assert(discovery.find("MqttEntities::kDiscoveryEntities") != std::string::npos);
    assert(discovery.find("entry.entityCategory") != std::string::npos);
}
} // namespace

/** Runs the MQTT topic and discovery entity table tests. */
int main()
{
    testDetectorFirmwareHasRetainedTopic();
    testDetectorFirmwareDiscoveryEntity();
    testExistingLeavesUnchanged();
    testResultsWithoutTopic();
    testLeavesAreUnique();
    testRetainedTypes();
    testDiscoveryEntities();
    testPublisherUsesEntityTables();
    std::cout << "MQTT entity tests passed\n";
    return 0;
}
