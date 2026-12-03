/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace RadmonPortalLinks
{
/**
 * Returns a copy of a user name with leading and trailing whitespace removed.
 *
 * @param value User name entered in the portal.
 * @return Trimmed copy.
 */
inline String trimUser(const String &value)
{
    String trimmed = value;
    trimmed.trim();
    return trimmed;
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
    static const char *hex = "0123456789ABCDEF";
    String out;
    for (size_t i = 0; i < input.length(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(input[i]);
        if ((c >= 'A' && c <= 'Z') ||
            (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') ||
            c == '-' || c == '_' || c == '.' || c == '~')
        {
            out += static_cast<char>(c);
        }
        else
        {
            out += '%';
            out += hex[(c >> 4) & 0x0F];
            out += hex[c & 0x0F];
        }
    }
    return out;
}

/**
 * Builds the public radmon.org station page link for a user.
 *
 * @param user Radmon user name; trimmed and URL-encoded.
 * @return Station page URL, or an empty string if the user name is blank.
 */
inline String buildRadmonStationUrl(const String &user)
{
    const String trimmedUser = trimUser(user);
    if (!trimmedUser.length())
    {
        return String();
    }

    return String("https://radmon.org/radmon.php?function=showuserpage&user=") + urlEncode(trimmedUser);
}
} // namespace RadmonPortalLinks
