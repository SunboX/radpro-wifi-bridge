/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

namespace OpenSenseMapTls
{
/**
 * Normalizes the value returned by `WiFiClientSecure::lastError()`.
 *
 * mbedTLS reports errors as negative codes; zero or positive values mean
 * "no error".
 *
 * @param code Raw value from `lastError()`.
 * @return The negative mbedTLS error code, or 0 if there is no error.
 */
inline int normalizeMbedTlsErrorCode(int code)
{
    return code < 0 ? code : 0;
}

/**
 * Checks for mbedTLS `MBEDTLS_ERR_CTR_DRBG_INPUT_TOO_BIG` (-0x0038).
 *
 * The publisher logs an extra hint for this error because it points to an
 * ESP32 mbedTLS random-generator problem rather than a server fault.
 *
 * @param code Normalized mbedTLS error code.
 * @return true if the code is -0x0038.
 */
inline bool isCtrDrbgInputTooLarge(int code)
{
    return code == -0x0038;
}

/**
 * Busy-waits until the client has response bytes (blocking).
 *
 * Blocks for at most `timeoutMs`; the signed elapsed-time comparison stays
 * correct across `millis()` wraparound. `idleFn` runs between polls. Only the
 * host tests use this helper; the publisher polls with
 * HttpPublishResponse::StatusReader instead.
 *
 * @param client Client exposing `int available()`.
 * @param timeoutMs Maximum wait in milliseconds.
 * @param nowFn Callable returning the current time in milliseconds.
 * @param idleFn Callable invoked once per idle poll.
 * @return true when at least one byte is available; false on timeout or if
 *         `available()` is negative.
 */
template <typename ClientLike, typename ClockFn, typename IdleFn>
bool waitForResponse(ClientLike &client,
                     unsigned long timeoutMs,
                     ClockFn nowFn,
                     IdleFn idleFn)
{
    const unsigned long start = nowFn();
    while (true)
    {
        int available = client.available();
        if (available > 0)
        {
            return true;
        }
        if (available < 0)
        {
            return false;
        }
        if (static_cast<long>(nowFn() - start) >= static_cast<long>(timeoutMs))
        {
            return false;
        }
        idleFn();
    }
}
} // namespace OpenSenseMapTls
