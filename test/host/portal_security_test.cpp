// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <vector>

#include <Arduino.h>
#include "ConfigPortal/PortalSecurity.h"

namespace
{
/** A CSRF token is valid only when it is non-empty and matches the expected token exactly. */
void testCsrfTokenValidation()
{
    assert(!PortalSecurity::isValidCsrfToken("", "abc123"));
    assert(!PortalSecurity::isValidCsrfToken("abc123", ""));
    assert(!PortalSecurity::isValidCsrfToken("abc124", "abc123"));
    assert(PortalSecurity::isValidCsrfToken("abc123", "abc123"));
}

/** missingRequiredFields() lists absent form fields in the expected order, and joinFieldNames() joins them with commas. */
void testMissingFieldReport()
{
    std::vector<const char *> expected = {
        "csrf",
        "mqttHost",
        "mqttPort",
        "mqttClient"};
    std::vector<String> present = {
        "csrf",
        "mqttPort"};

    const std::vector<String> missing = PortalSecurity::missingRequiredFields(expected, present);
    assert(missing.size() == 2);
    assert(missing[0] == "mqttHost");
    assert(missing[1] == "mqttClient");
    assert(PortalSecurity::joinFieldNames(missing) == "mqttHost,mqttClient");
}

/** The change report records only the names of changed fields, never their values. */
void testChangedFieldNamesDoNotIncludeValues()
{
    std::vector<String> changed;
    PortalSecurity::appendChangedField(changed, "mqttPassword", true);
    PortalSecurity::appendChangedField(changed, "mqttHost", false);
    PortalSecurity::appendChangedField(changed, "mqttTopic", true);

    assert(changed.size() == 2);
    assert(PortalSecurity::joinFieldNames(changed) == "mqttPassword,mqttTopic");
}
} // namespace

/**
 * Runs the portal security tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testCsrfTokenValidation();
    testMissingFieldReport();
    testChangedFieldNamesDoNotIncludeValues();
    return 0;
}
