// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "OpenSenseMap/OpenSenseMapPortalLinks.h"

using OpenSenseMapPortalLinks::buildOpenSenseMapBoxUrl;
using OpenSenseMapPortalLinks::buildOpenSenseMapSensorSettingsUrl;

/** An empty box ID yields no explore link. */
static void testReturnsEmptyBoxUrlWhenBoxIdMissing()
{
    assert(std::string(buildOpenSenseMapBoxUrl("")).empty());
}

/** The explore link uses the box ID with surrounding whitespace trimmed. */
static void testBuildsExploreUrlFromTrimmedBoxId()
{
    const std::string url = buildOpenSenseMapBoxUrl("  box-123  ");
    assert(url == "https://opensensemap.org/explore/box-123");
}

/** The sensor settings link is empty when the box ID is missing. */
static void testReturnsEmptyUrlWhenBoxIdMissing()
{
    assert(std::string(buildOpenSenseMapSensorSettingsUrl("", "sensor-123")).empty());
}

/** The sensor settings link is empty when the sensor ID is missing. */
static void testReturnsEmptyUrlWhenSensorIdMissing()
{
    assert(std::string(buildOpenSenseMapSensorSettingsUrl("box-123", "")).empty());
}

/** The sensor settings link points at the trimmed box ID's sensor edit page. */
static void testBuildsSettingsUrlFromTrimmedIds()
{
    const std::string url = buildOpenSenseMapSensorSettingsUrl("  box-123  ", "  sensor-123  ");
    assert(url == "https://opensensemap.org/account/box-123/edit/sensors");
}

/**
 * Runs the openSenseMap portal link tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testReturnsEmptyBoxUrlWhenBoxIdMissing();
    testBuildsExploreUrlFromTrimmedBoxId();
    testReturnsEmptyUrlWhenBoxIdMissing();
    testReturnsEmptyUrlWhenSensorIdMissing();
    testBuildsSettingsUrlFromTrimmedIds();
    std::cout << "openSenseMap portal link tests passed\n";
    return 0;
}
