// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "OpenRadiation/OpenRadiationProtocol.h"

namespace
{
/** Measurements go to the live OpenRadiation submit host as JSON, and lookups use the request host. */
void testUsesLiveSubmitHostAndJsonMediaType()
{
    assert(std::string(OpenRadiationProtocol::kSubmitHost) == "submit.openradiation.net");
    assert(std::string(OpenRadiationProtocol::kRequestHost) == "request.openradiation.net");
    assert(std::string(OpenRadiationProtocol::kContentType) == "application/json");
}

/** A configured apparatus ID takes precedence over the detector device ID. */
void testConfiguredApparatusIdWins()
{
    const String configured = OpenRadiationProtocol::resolveApparatusId("custom-sensor-id", "device-123");
    assert(std::string(configured.c_str()) == "custom-sensor-id");
}

/** Without a configured apparatus ID, the detector device ID is used. */
void testDeviceIdFallbackIsUsedWhenConfigMissing()
{
    const String fallback = OpenRadiationProtocol::resolveApparatusId("", "device-123");
    assert(std::string(fallback.c_str()) == "device-123");
}

/** The measurement lookup path uses the trimmed report UUID and API key and requests the complete response without the enclosed object. */
void testBuildsMeasurementLookupPathFromTrimmedValues()
{
    const String path = OpenRadiationProtocol::buildMeasurementLookupPath(
        "  bbf2ff7c-83f8-4d62-a5ab-900e216bb170  ",
        "  api-key-123  ");
    assert(std::string(path.c_str()) ==
           "/measurements/bbf2ff7c-83f8-4d62-a5ab-900e216bb170?apiKey=api-key-123&response=complete&withEnclosedObject=no");
}

/** A missing report UUID or API key yields an empty lookup path. */
void testReturnsEmptyLookupPathWhenInputsMissing()
{
    assert(std::string(OpenRadiationProtocol::buildMeasurementLookupPath("", "api-key").c_str()).empty());
    assert(std::string(OpenRadiationProtocol::buildMeasurementLookupPath("uuid", "").c_str()).empty());
}
} // namespace

/**
 * Runs the OpenRadiation protocol tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testUsesLiveSubmitHostAndJsonMediaType();
    testConfiguredApparatusIdWins();
    testDeviceIdFallbackIsUsedWhenConfigMissing();
    testBuildsMeasurementLookupPathFromTrimmedValues();
    testReturnsEmptyLookupPathWhenInputsMissing();
    std::cout << "openradiation protocol tests passed\n";
    return 0;
}
