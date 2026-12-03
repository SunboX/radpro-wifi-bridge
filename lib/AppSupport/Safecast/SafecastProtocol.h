/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <cstdint>
#include <cstdio>

namespace SafecastProtocol
{
static constexpr const char *kProductionApiBaseUrl = "https://api.safecast.org";
static constexpr const char *kTestApiBaseUrl = "https://dev.safecast.org";
static constexpr const char *kMeasurementPath = "/measurements.json";
static constexpr const char *kContentType = "application/json";

struct Endpoint
{
    bool secure = true;
    uint16_t port = 443;
    String host;
    String basePath;
    String baseUrl;
};

/**
 * Returns a copy without leading and trailing whitespace.
 *
 * @param value Text to trim.
 * @return Trimmed copy.
 */
inline String trimCopy(const String &value)
{
    String trimmed = value;
    trimmed.trim();
    return trimmed;
}

/**
 * Trims whitespace and removes trailing slashes, keeping a lone "/".
 *
 * @param value URL or path.
 * @return Normalized copy.
 */
inline String trimTrailingSlash(const String &value)
{
    String normalized = trimCopy(value);
    while (normalized.length() > 1 && normalized[normalized.length() - 1] == '/')
    {
        normalized = normalized.substring(0, normalized.length() - 1);
    }
    return normalized;
}

/**
 * Normalizes a base URL entered in the portal or restored from a backup.
 *
 * @param value Base URL.
 * @return URL without surrounding whitespace and trailing slashes.
 */
inline String normalizeBaseUrl(const String &value)
{
    return trimTrailingSlash(value);
}

/**
 * Chooses the Safecast API base URL to upload to.
 *
 * Priority: custom URL, then the Safecast test API (dev.safecast.org) if
 * selected, then the configured production URL, then the default production
 * API.
 *
 * @param productionBaseUrl Configured production base URL; may be empty.
 * @param useTestApi true to use the Safecast test API.
 * @param customBaseUrl Custom override URL; may be empty.
 * @return Normalized base URL (not validated; see parseBaseUrl()).
 */
inline String resolveBaseUrl(const String &productionBaseUrl,
                             bool useTestApi,
                             const String &customBaseUrl)
{
    const String normalizedCustom = normalizeBaseUrl(customBaseUrl);
    if (normalizedCustom.length())
    {
        return normalizedCustom;
    }

    if (useTestApi)
    {
        return normalizeBaseUrl(String(kTestApiBaseUrl));
    }

    const String normalizedProduction = normalizeBaseUrl(productionBaseUrl);
    if (normalizedProduction.length())
    {
        return normalizedProduction;
    }

    return String(kProductionApiBaseUrl);
}

/**
 * Percent-encodes a query parameter value.
 *
 * Keeps the RFC 3986 unreserved characters (`A-Z a-z 0-9 - _ . ~`) and
 * encodes every other byte as `%XX`.
 *
 * @param input Raw value.
 * @return Encoded value.
 */
inline String urlEncode(const String &input)
{
    String encoded;
    for (size_t i = 0; i < input.length(); ++i)
    {
        const char c = input[i];
        if ((c >= '0' && c <= '9') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            c == '-' || c == '_' || c == '.' || c == '~')
        {
            encoded += c;
        }
        else
        {
            char buffer[4];
            std::snprintf(buffer, sizeof(buffer), "%%%02X", static_cast<unsigned char>(c));
            encoded += buffer;
        }
    }
    return encoded;
}

/**
 * Splits an `http://` or `https://` base URL into connection parameters.
 *
 * Accepts an optional `:port` (1-65535) and base path; the default port is
 * 443 for HTTPS and 80 for HTTP. The port is not split off when the
 * authority contains `]` (IPv6 literal). Query strings and user info are not
 * handled specially.
 *
 * @param value Base URL.
 * @param out Receives scheme, port, host, base path (without trailing slash)
 *        and the normalized URL; only written when the scheme, authority and
 *        port are valid.
 * @return true if the URL is usable and has a non-empty host.
 */
inline bool parseBaseUrl(const String &value, Endpoint &out)
{
    const String normalized = normalizeBaseUrl(value);
    const int schemeEnd = normalized.indexOf("://");
    if (schemeEnd <= 0)
    {
        return false;
    }

    const String scheme = normalized.substring(0, schemeEnd);
    const bool secure = scheme.equalsIgnoreCase("https");
    if (!secure && !scheme.equalsIgnoreCase("http"))
    {
        return false;
    }

    const String authorityAndPath = normalized.substring(schemeEnd + 3);
    if (!authorityAndPath.length())
    {
        return false;
    }

    const int pathStart = authorityAndPath.indexOf('/');
    String authority = pathStart >= 0 ? authorityAndPath.substring(0, pathStart) : authorityAndPath;
    String path = pathStart >= 0 ? authorityAndPath.substring(pathStart) : String();
    authority.trim();
    if (!authority.length())
    {
        return false;
    }

    uint16_t port = secure ? 443 : 80;
    const int portSeparator = authority.lastIndexOf(':');
    if (portSeparator > 0 && portSeparator + 1 < static_cast<int>(authority.length()) && authority.indexOf(']') < 0)
    {
        const String portText = authority.substring(portSeparator + 1);
        const long parsedPort = portText.toInt();
        if (parsedPort <= 0 || parsedPort > 65535)
        {
            return false;
        }
        port = static_cast<uint16_t>(parsedPort);
        authority = authority.substring(0, portSeparator);
    }

    path = trimTrailingSlash(path);
    if (path == "/")
    {
        path = String();
    }

    out.secure = secure;
    out.port = port;
    out.host = authority;
    out.basePath = path;
    out.baseUrl = normalized;
    return out.host.length() > 0;
}

/**
 * Builds the request target for `POST /measurements.json`.
 *
 * The Safecast API takes the API key as the `api_key` query parameter, so
 * the result contains the secret and must only be logged after
 * SafecastLogRedaction::redactUrlForLogs().
 *
 * @param endpoint Parsed endpoint (its base path is prepended).
 * @param apiKey Safecast API key; URL-encoded.
 * @return Path with query string.
 */
inline String buildMeasurementPath(const Endpoint &endpoint, const String &apiKey)
{
    String path = endpoint.basePath;
    path += kMeasurementPath;
    path += "?api_key=";
    path += urlEncode(apiKey);
    return path;
}

/**
 * Builds the full measurement URL including the API key.
 *
 * Used only to produce the redacted URL for logs and the portal; it
 * contains the secret until redacted.
 *
 * @param resolvedBaseUrl Base URL from resolveBaseUrl().
 * @param apiKey Safecast API key; URL-encoded.
 * @return Absolute URL with query string.
 */
inline String buildMeasurementUrl(const String &resolvedBaseUrl, const String &apiKey)
{
    String url = normalizeBaseUrl(resolvedBaseUrl);
    url += kMeasurementPath;
    url += "?api_key=";
    url += urlEncode(apiKey);
    return url;
}
} // namespace SafecastProtocol
