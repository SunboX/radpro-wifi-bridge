// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "Radmon/RadmonPortalLinks.h"

using RadmonPortalLinks::buildRadmonStationUrl;

namespace
{
/** An empty Radmon user name yields no station link. */
void testReturnsEmptyUrlWhenUserMissing()
{
    assert(std::string(buildRadmonStationUrl("")).empty());
}

/** The Radmon station link uses the user name with surrounding whitespace trimmed. */
void testBuildsStationUrlFromTrimmedUser()
{
    const std::string url = buildRadmonStationUrl("  SunboX  ").c_str();
    assert(url == "https://radmon.org/radmon.php?function=showuserpage&user=SunboX");
}
} // namespace

/**
 * Runs the Radmon portal link tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testReturnsEmptyUrlWhenUserMissing();
    testBuildsStationUrlFromTrimmedUser();
    std::cout << "radmon portal link tests passed\n";
    return 0;
}
