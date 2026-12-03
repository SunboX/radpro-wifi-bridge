/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <cstdint>

namespace UsbAttachDelayPolicy
{
// Time a newly enumerated device gets to settle before the first open attempt.
constexpr unsigned long kSettleDelayMs = 250UL;
// Time after the settle point during which an attached device that has not
// opened yet is not treated as stalled by the recovery policies.
constexpr uint32_t kOpeningGraceMs = 15000;

/**
 * Tells whether a device observed at `readyAt` is still in its opening grace
 * period. Pure function; safe from any task.
 *
 * Uses a signed difference of wrapping timestamps, so it stays correct across
 * a millis() wraparound as long as both values are within 2^31 ms.
 *
 * @param now Current millis() timestamp.
 * @param readyAt Settle point from readyAt(), or 0 when no device is observed.
 * @return true when readyAt is non-zero and `now` lies in
 *         [readyAt - kSettleDelayMs, readyAt + kOpeningGraceMs).
 */
inline bool inOpeningGrace(uint32_t now, uint32_t readyAt)
{
    // readyAt can still be one settle interval in the future.
    const int32_t sinceReady = static_cast<int32_t>(now - readyAt);
    return readyAt != 0 && sinceReady >= -static_cast<int32_t>(kSettleDelayMs) &&
           sinceReady < static_cast<int32_t>(kOpeningGraceMs);
}

/**
 * Computes the settle point of a device observed at `observedAtMs`.
 *
 * @param observedAtMs millis() timestamp of the NEW_DEV event.
 * @return observedAtMs + kSettleDelayMs, wrapping modulo 2^32. A result of
 *         0 is indistinguishable from "no device" for the callers.
 */
inline unsigned long readyAt(unsigned long observedAtMs)
{
    return observedAtMs + kSettleDelayMs;
}

/**
 * Computes how long to wait until `readyAt`. Works for ms and for FreeRTOS
 * ticks as long as all arguments use the same unit.
 *
 * The unsigned difference readyAt - now is wraparound-safe. Bounding it by
 * maximumDelay treats a deadline already passed (a huge difference) as no wait.
 *
 * @param now Current timestamp.
 * @param readyAt Deadline, or 0 for none.
 * @param maximumDelay Longest wait that can be legitimate, normally the delay
 *        that was added to form readyAt.
 * @return Remaining wait in the same unit, 0 when readyAt is 0, reached, or
 *         further away than maximumDelay.
 */
inline uint32_t remainingDelay(uint32_t now, uint32_t readyAt, uint32_t maximumDelay)
{
    const uint32_t remaining = readyAt - now;
    return readyAt != 0 && remaining <= maximumDelay ? remaining : 0;
}
} // namespace UsbAttachDelayPolicy
