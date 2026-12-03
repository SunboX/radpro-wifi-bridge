// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "Safecast/SafecastLogRedaction.h"

namespace
{
/** The Safecast api_key query parameter is masked in logged URLs while other parameters stay readable. */
void testRedactsApiKeyInsideQueryString()
{
    const String url = "https://api.safecast.org/measurements.json?api_key=abcd1234wxyz&foo=bar";
    const std::string redacted = SafecastLogRedaction::redactUrlForLogs(url).c_str();

    assert(redacted.find("api_key=***REDACTED***") != std::string::npos);
    assert(redacted.find("abcd1234wxyz") == std::string::npos);
    assert(redacted.find("foo=bar") != std::string::npos);
}

/** A URL without api_key is returned unchanged. */
void testLeavesUrlsWithoutApiKeyUntouched()
{
    const String url = "https://api.safecast.org/measurements.json?foo=bar";
    const std::string redacted = SafecastLogRedaction::redactUrlForLogs(url).c_str();

    assert(redacted == url.c_str());
}

/** maskSecretForDisplay() keeps the first and last four characters and masks the rest. */
void testMasksApiKeyForDisplay()
{
    const std::string masked = SafecastLogRedaction::maskSecretForDisplay("abcd1234wxyz").c_str();

    assert(masked == "abcd********wxyz");
}

/** A key shorter than eight characters is shown only as "Configured". */
void testReturnsConfiguredPlaceholderWhenKeyTooShort()
{
    const std::string masked = SafecastLogRedaction::maskSecretForDisplay("abc").c_str();

    assert(masked == "Configured");
}
} // namespace

/**
 * Runs the Safecast log redaction tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testRedactsApiKeyInsideQueryString();
    testLeavesUrlsWithoutApiKeyUntouched();
    testMasksApiKeyForDisplay();
    testReturnsConfiguredPlaceholderWhenKeyTooShort();
    std::cout << "safecast log redaction tests passed\n";
    return 0;
}
