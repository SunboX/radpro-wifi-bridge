// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "Safecast/SafecastProtocol.h"

namespace
{
/** Without the test toggle or a custom URL, the production Safecast API is used. */
void testResolvesProductionBaseUrlByDefault()
{
    const std::string url = SafecastProtocol::resolveBaseUrl(
        SafecastProtocol::kProductionApiBaseUrl,
        false,
        "").c_str();

    assert(url == "https://api.safecast.org");
}

/** The test toggle selects the Safecast development API. */
void testResolvesTestBaseUrlWhenRequested()
{
    const std::string url = SafecastProtocol::resolveBaseUrl(
        SafecastProtocol::kProductionApiBaseUrl,
        true,
        "").c_str();

    assert(url == "https://dev.safecast.org");
}

/** A custom base URL wins over the test toggle and is trimmed of whitespace and the trailing slash. */
void testCustomBaseUrlOverridesTestToggle()
{
    const std::string url = SafecastProtocol::resolveBaseUrl(
        SafecastProtocol::kProductionApiBaseUrl,
        true,
        " https://example.invalid/custom/ ");

    assert(url == "https://example.invalid/custom");
}

/** An HTTPS base URL parses to a secure endpoint on port 443 with its base path. */
void testParsesHttpsBaseUrlWithPath()
{
    SafecastProtocol::Endpoint endpoint;
    const bool ok = SafecastProtocol::parseBaseUrl("https://api.safecast.org/root", endpoint);

    assert(ok);
    assert(endpoint.secure);
    assert(std::string(endpoint.host.c_str()) == "api.safecast.org");
    assert(endpoint.port == 443);
    assert(std::string(endpoint.basePath.c_str()) == "/root");
}

/** An HTTP base URL with an explicit port parses to an insecure endpoint on that port, without the trailing slash. */
void testParsesHttpBaseUrlWithExplicitPort()
{
    SafecastProtocol::Endpoint endpoint;
    const bool ok = SafecastProtocol::parseBaseUrl("http://localhost:8080/api/", endpoint);

    assert(ok);
    assert(!endpoint.secure);
    assert(std::string(endpoint.host.c_str()) == "localhost");
    assert(endpoint.port == 8080);
    assert(std::string(endpoint.basePath.c_str()) == "/api");
}

/** The measurement path appends the URL-encoded API key to the endpoint base path. */
void testBuildsMeasurementPathWithEscapedApiKey()
{
    SafecastProtocol::Endpoint endpoint;
    assert(SafecastProtocol::parseBaseUrl("https://api.safecast.org/root", endpoint));

    const std::string path = SafecastProtocol::buildMeasurementPath(endpoint, "abc 123").c_str();
    assert(path == "/root/measurements.json?api_key=abc%20123");
}
} // namespace

/**
 * Runs the Safecast protocol tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testResolvesProductionBaseUrlByDefault();
    testResolvesTestBaseUrlWhenRequested();
    testCustomBaseUrlOverridesTestToggle();
    testParsesHttpsBaseUrlWithPath();
    testParsesHttpBaseUrlWithExplicitPort();
    testBuildsMeasurementPathWithEscapedApiKey();
    std::cout << "safecast protocol tests passed\n";
    return 0;
}
