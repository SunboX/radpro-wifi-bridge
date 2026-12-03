// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Mqtt/MqttWrite.h"
#include <cassert>
#include <climits>

/**
 * Verifies MqttWrite::sendPacket(): partial writes and EINTR/EWOULDBLOCK retries complete the packet
 * across a 32-bit clock wraparound, a socket that never accepts data times out after exactly
 * MqttWrite::deadlineMs, partial progress does not renew the deadline, a closed socket maps to EPIPE,
 * other errors pass through, and an empty packet succeeds without sending.
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    const uint8_t packet[]{1, 2, 3, 4};
    // Start 40 ms before the 32-bit millis() wrap so the deadline arithmetic crosses it.
    uint32_t time = UINT32_MAX - 40;
    /**
     * Fake clock.
     * @return Current fake time in milliseconds.
     */
    auto now = [&] { return time; };
    /** Fake wait that advances the clock by 10 ms. */
    auto wait = [&] { time += 10; };
    unsigned calls = 0;
    /**
     * Fake send that accepts one byte, fails with EINTR, then EWOULDBLOCK, then accepts the rest.
     * @param p Next byte to send.
     * @param length Bytes still to send.
     * @return Bytes accepted, or -1 with errno set.
     */
    auto partial = [&](const uint8_t *p, size_t length) {
        switch (++calls)
        {
        case 1:
            assert(p == packet && length == 4);
            return 1;
        case 2:
            errno = EINTR;
            return -1;
        case 3:
            errno = EWOULDBLOCK;
            return -1;
        default:
            assert(p == packet + 1 && length == 3);
            return 3;
        }
    };
    assert(MqttWrite::sendPacket(packet, 4, partial, now, wait) == 0 && calls == 4);

    const auto started = time;
    /**
     * Fake send whose socket buffer stays full.
     * @return Always -1 with errno set to EAGAIN.
     */
    auto full = [](const uint8_t *, size_t) { errno = EAGAIN; return -1; };
    assert(MqttWrite::sendPacket(packet, 4, full, now, wait) == ETIMEDOUT);
    assert(time - started == MqttWrite::deadlineMs);

    calls = 0;
    /**
     * Fake send that accepts one byte per call but takes 130 ms each time.
     * @return Always 1.
     */
    auto slowProgress = [&](const uint8_t *, size_t) { ++calls; time += 130; return 1; };
    assert(MqttWrite::sendPacket(packet, 4, slowProgress, now, wait) == ETIMEDOUT && calls == 2);
    /**
     * Fake send on a socket the peer closed.
     * @return Always 0.
     */
    auto closed = [](const uint8_t *, size_t) { return 0; };
    /**
     * Fake send on a reset connection.
     * @return Always -1 with errno set to ECONNRESET.
     */
    auto reset = [](const uint8_t *, size_t) { errno = ECONNRESET; return -1; };
    assert(MqttWrite::sendPacket(packet, 4, closed, now, wait) == EPIPE);
    assert(MqttWrite::sendPacket(packet, 4, reset, now, wait) == ECONNRESET);
    assert(MqttWrite::sendPacket(packet, 0, reset, now, wait) == 0);
}
