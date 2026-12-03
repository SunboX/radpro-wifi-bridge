// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "OpenRadiation/OpenRadiationPortalLinks.h"

using OpenRadiationPortalLinks::buildOpenRadiationMapUrl;

namespace
{
/** Coordinates of 0/0 count as unset and yield no map link. */
void testReturnsEmptyMapUrlWhenCoordinatesMissing()
{
    assert(std::string(buildOpenRadiationMapUrl(0.0f, 0.0f).c_str()).empty());
}

/** Latitude beyond 90 degrees or longitude beyond 180 degrees yields no map link. */
void testReturnsEmptyMapUrlWhenCoordinatesOutOfRange()
{
    assert(std::string(buildOpenRadiationMapUrl(91.0f, 13.0f).c_str()).empty());
    assert(std::string(buildOpenRadiationMapUrl(52.5f, 181.0f).c_str()).empty());
}

/** Valid coordinates produce the OpenRadiation map URL at zoom 14 with six decimal places. */
void testBuildsMapUrlFromCoordinates()
{
    const std::string url = buildOpenRadiationMapUrl(52.520008f, 13.404954f);
    assert(url == "https://request.openradiation.net/openradiation/14/52.520008/13.404954");
}
} // namespace

/**
 * Runs the OpenRadiation portal link tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testReturnsEmptyMapUrlWhenCoordinatesMissing();
    testReturnsEmptyMapUrlWhenCoordinatesOutOfRange();
    testBuildsMapUrlFromCoordinates();
    std::cout << "openradiation portal link tests passed\n";
    return 0;
}
