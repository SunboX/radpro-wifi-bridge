/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <stdint.h>

/**
 * Wraparound-safe absolute deadlines on the 32-bit `millis()` clock.
 *
 * `millis()` wraps to 0 after about 49.7 days. Storing `millis() + delay` and
 * comparing it with `now < deadline` breaks at the wrap: a deadline set just
 * before the wrap stays "in the future" for another 49.7 days, and a deadline
 * that overflowed past 0 is treated as already expired. These helpers compare
 * the signed 32-bit difference instead, which is correct for any delay shorter
 * than about 24.8 days (2^31 ms).
 *
 * The value 0 is reserved as "no deadline". `after()` never returns 0, so a
 * caller can keep using 0 as its "unset" marker without losing a deadline that
 * happens to land exactly on the wrap.
 */
namespace MillisDeadline
{
/**
 * Computes the deadline that lies `delayMs` after `nowMs`.
 *
 * @param nowMs Current `millis()` value.
 * @param delayMs Delay in milliseconds; must be below 2^31 ms (about 24.8 days).
 * @return Deadline in `millis()` time, never 0 (a sum that wraps to exactly 0
 *         is moved to 1 ms later so it is not mistaken for "no deadline").
 */
inline uint32_t after(uint32_t nowMs, uint32_t delayMs)
{
    const uint32_t deadline = nowMs + delayMs;
    if (deadline == 0)
    {
        return 1;
    }
    return deadline;
}

/**
 * Tells whether a deadline is set and still in the future.
 *
 * @param nowMs Current `millis()` value.
 * @param deadlineMs Deadline from `after()`, or 0 for "no deadline".
 * @return true while `deadlineMs` is non-zero and `nowMs` has not reached it;
 *         false when no deadline is set or it has passed.
 */
inline bool pending(uint32_t nowMs, uint32_t deadlineMs)
{
    return deadlineMs != 0 && static_cast<int32_t>(nowMs - deadlineMs) < 0;
}
} // namespace MillisDeadline
