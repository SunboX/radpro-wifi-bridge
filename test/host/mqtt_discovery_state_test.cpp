// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include "Mqtt/MqttDiscoveryState.h"

namespace
{
constexpr size_t kEntityCount = 10;

/**
 * Publishes the version entity and every detector entity.
 *
 * @param progress Progress to drive to completion.
 */
void publishAll(MqttDiscoveryProgress &progress)
{
    if (!progress.versionDone())
    {
        progress.markVersionDone();
    }
    while (progress.nextEntity(kEntityCount) < kEntityCount)
    {
        progress.advance(kEntityCount);
    }
}

/** A full pass publishes the version entity first and every entity once. */
void testFullPassCompletes()
{
    MqttDiscoveryProgress progress;
    assert(!progress.complete());
    assert(!progress.versionDone());
    assert(progress.nextEntity(kEntityCount) == 0);
    progress.markVersionDone();
    for (size_t i = 0; i < kEntityCount; ++i)
    {
        assert(!progress.complete());
        assert(progress.nextEntity(kEntityCount) == i);
        progress.advance(kEntityCount);
    }
    assert(progress.complete());
    assert(progress.nextEntity(kEntityCount) == kEntityCount);
}

/**
 * The detector model arrives after the first entities went out with the
 * fallback model. restart() must resend those entities too, not only the rest.
 */
void testRestartAfterPartialPassResendsEarlyEntities()
{
    MqttDiscoveryProgress progress;
    progress.markVersionDone();
    progress.advance(kEntityCount);
    progress.advance(kEntityCount);
    assert(progress.nextEntity(kEntityCount) == 2);

    progress.restart();
    assert(!progress.complete());
    assert(!progress.versionDone());
    assert(progress.nextEntity(kEntityCount) == 0);
}

/** A device name or model change after completion resends everything. */
void testRestartAfterCompletionResendsEverything()
{
    MqttDiscoveryProgress progress;
    publishAll(progress);
    assert(progress.complete());

    progress.restart();
    assert(!progress.complete());
    assert(!progress.versionDone());
    assert(progress.nextEntity(kEntityCount) == 0);
    publishAll(progress);
    assert(progress.complete());
}

/** A bridge firmware change resends only the version entity. */
void testRestartVersionResendsOnlyTheVersionEntity()
{
    MqttDiscoveryProgress progress;
    publishAll(progress);
    progress.restartVersion();
    assert(!progress.complete());
    assert(!progress.versionDone());
    assert(progress.nextEntity(kEntityCount) == kEntityCount);
    progress.finishIfDone(kEntityCount);
    assert(!progress.complete()); // Version entity still missing.
    progress.markVersionDone();
    progress.finishIfDone(kEntityCount);
    assert(progress.complete());
}

/** advance() past the last entity is harmless. */
void testAdvanceIsBounded()
{
    MqttDiscoveryProgress progress;
    progress.markVersionDone();
    for (size_t i = 0; i < kEntityCount + 3; ++i)
    {
        progress.advance(kEntityCount);
    }
    assert(progress.complete());
    assert(progress.nextEntity(kEntityCount) == kEntityCount);
}

/** Fallbacks name no detector type; reported values always win. */
void testDeviceBlockValues()
{
    assert(MqttDiscoveryDevice::model("") == "Rad Pro detector");
    assert(MqttDiscoveryDevice::model("Bosean FS-5000") == "Bosean FS-5000");

    assert(MqttDiscoveryDevice::manufacturer("") == "");
    assert(MqttDiscoveryDevice::manufacturer("Bosean FS-5000") == "Bosean");
    assert(MqttDiscoveryDevice::manufacturer("FNIRSI GC-01 (APM32F103CB)") == "FNIRSI");
    assert(MqttDiscoveryDevice::manufacturer("Detector") == "");
    assert(MqttDiscoveryDevice::manufacturer(" Leading") == "");

    assert(MqttDiscoveryDevice::name("", "", "") == "RadPro WiFi Bridge");
    assert(MqttDiscoveryDevice::name("", "", "0123abcd") == "0123abcd");
    assert(MqttDiscoveryDevice::name("", "Bosean FS-5000", "0123abcd") == "Bosean FS-5000");
    assert(MqttDiscoveryDevice::name("Garden", "Bosean FS-5000", "0123abcd") == "Garden");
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
 * Asserts that restartDiscovery() follows an assignment closely.
 *
 * @param source Source file contents.
 * @param assignment Statement that changes a value in the device block.
 */
void assertRestartFollows(const std::string &source, const char *assignment)
{
    const size_t at = source.find(assignment);
    assert(at != std::string::npos);
    const size_t restart = source.find("restartDiscovery();", at);
    assert(restart != std::string::npos);
    assert(restart - at < 300);
}

/** Every change of a device block value restarts discovery as a whole. */
void testPublisherRestartsDiscoveryOnDeviceChanges()
{
    const std::string publisher = readSource("lib/AppSupport/Mqtt/MqttPublisher.cpp");
    assertRestartFollows(publisher, "deviceModel_ = value;");
    assertRestartFollows(publisher, "deviceFirmware_ = value;");
    assertRestartFollows(publisher, "deviceSlug_ = makeSlug(value);");
    assertRestartFollows(publisher, "currentDeviceName_ = config_.deviceName;");

    const std::string discovery = readSource("lib/AppSupport/Mqtt/MqttPublisherDiscovery.cpp");
    assert(discovery.find("\"Bosean\"") == std::string::npos);
    assert(discovery.find("FS-600") == std::string::npos);
}
} // namespace

/** Runs the discovery progress and device block tests. */
int main()
{
    testFullPassCompletes();
    testRestartAfterPartialPassResendsEarlyEntities();
    testRestartAfterCompletionResendsEverything();
    testRestartVersionResendsOnlyTheVersionEntity();
    testAdvanceIsBounded();
    testDeviceBlockValues();
    testPublisherRestartsDiscoveryOnDeviceChanges();
    std::cout << "MQTT discovery state tests passed\n";
    return 0;
}
