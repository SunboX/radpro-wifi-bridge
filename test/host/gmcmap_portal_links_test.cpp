// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "GmcMap/GmcMapPortalLinks.h"

using GmcMapPortalLinks::buildGmcMapDeviceHistoryUrl;

namespace
{
/** An empty Geiger counter ID yields no history link. */
void testReturnsEmptyUrlWhenDeviceIdMissing()
{
    assert(std::string(buildGmcMapDeviceHistoryUrl("")).empty());
}

/** The GMCmap history link uses the Geiger counter ID with surrounding whitespace trimmed. */
void testBuildsDeviceHistoryUrlFromTrimmedDeviceId()
{
    const std::string url = buildGmcMapDeviceHistoryUrl("  94667115109  ").c_str();
    assert(url == "https://www.gmcmap.com/historyData.asp?Param_ID=94667115109&systemTimeZone=1");
}
} // namespace

/**
 * Runs the GMCmap portal link tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testReturnsEmptyUrlWhenDeviceIdMissing();
    testBuildsDeviceHistoryUrlFromTrimmedDeviceId();
    std::cout << "gmcmap portal link tests passed\n";
    return 0;
}
