// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cstdint>

namespace ClientTimeout
{
/**
 * Applies one timeout to every blocking phase of an Arduino network client.
 *
 * Arduino-ESP32 3.x keeps two separate values, both in milliseconds.
 * `NetworkClient::setConnectionTimeout()` bounds the TCP connect and each
 * socket send and receive (SO_SNDTIMEO/SO_RCVTIMEO). `Stream::setTimeout()`
 * bounds only the buffered Stream readers such as readStringUntil(); it is not
 * virtual and never reaches the socket. Core 2.x set both through setTimeout()
 * and took seconds, so calling setTimeout() alone would now leave the connect
 * at its default. The TLS handshake has its own limit (setHandshakeTimeout()).
 *
 * Call before connect(). Does not block.
 *
 * @tparam Client Type with `setConnectionTimeout(uint32_t)` and
 *         `setTimeout(unsigned long)`, for example WiFiClient or WiFiClientSecure.
 * @param client Client to configure; modified in place.
 * @param timeoutMs Timeout in milliseconds, 1 to INT32_MAX. The framework
 *        stores it as `int`.
 */
template <typename Client>
void apply(Client &client, uint32_t timeoutMs)
{
    client.setConnectionTimeout(timeoutMs);
    client.setTimeout(timeoutMs);
}
} // namespace ClientTimeout
