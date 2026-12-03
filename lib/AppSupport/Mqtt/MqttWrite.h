/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cerrno>
#include <cstddef>
#include <cstdint>

namespace MqttWrite
{
/** Upper bound in milliseconds for writing one complete MQTT packet. */
constexpr uint32_t deadlineMs = 250;

/**
 * Writes one complete MQTT packet through a non-blocking send function.
 *
 * Retries partial sends and would-block results until the packet is written
 * or deadlineMs has passed since the call started. Host-compilable; the
 * callers inject the socket, clock and wait.
 *
 * PubSubClient needs a complete MQTT packet or a new TCP connection.
 * Partial progress cannot renew the deadline for the rest of the packet.
 *
 * @param data First byte of the packet. Not null unless size is 0. Not owned.
 * @param size Packet length in bytes. 0 returns success immediately.
 * @param send Callable `send(const uint8_t *data, size_t size)` that returns
 *        the number of bytes written (> 0), 0 when the peer closed, or a
 *        negative value with the reason in `errno`.
 * @param now Callable returning a 32-bit millisecond clock. The elapsed time
 *        is computed wraparound-safe.
 * @param wait Callable invoked after EAGAIN, EWOULDBLOCK or EINTR before the
 *        next attempt, for example a 1 ms delay.
 * @return 0 when the whole packet was written, ETIMEDOUT when the deadline
 *         passed, EPIPE when send returned 0, or the `errno` of another send
 *         failure.
 */
template<class Send, class Now, class Wait>
int sendPacket(const uint8_t *data, size_t size, Send send, Now now, Wait wait)
{
    const uint32_t started = now();
    while (size)
    {
        if (uint32_t(now() - started) >= deadlineMs)
        {
            return ETIMEDOUT;
        }
        const auto sent = send(data, size);
        if (sent > 0)
        {
            data += sent;
            size -= static_cast<size_t>(sent);
            continue;
        }
        if (sent == 0)
        {
            return EPIPE;
        }
        const int error = errno;
        if (error != EAGAIN && error != EWOULDBLOCK && error != EINTR)
        {
            return error;
        }
        wait();
    }
    return 0;
}
}
