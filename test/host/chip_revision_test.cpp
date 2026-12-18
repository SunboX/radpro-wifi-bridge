// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <cstring>
#include "DeviceInfo/ChipRevision.h"

/**
 * Verifies the "major.minor" text of chip revisions, including the largest possible value.
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    char text[ChipRevision::kTextSize];
    ChipRevision::format(2, text);
    assert(strcmp(text, "0.2") == 0);
    ChipRevision::format(0, text);
    assert(strcmp(text, "0.0") == 0);
    ChipRevision::format(301, text);
    assert(strcmp(text, "3.1") == 0);
    ChipRevision::format(UINT16_MAX, text);
    assert(strcmp(text, "655.35") == 0);
    return 0;
}
