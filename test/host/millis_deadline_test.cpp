// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <cstdint>
#include <iostream>

#include "Runtime/MillisDeadline.h"

namespace
{
/**
 * Verifies that a deadline set in the middle of the clock range behaves like
 * a plain comparison: pending before it, expired at and after it.
 */
void testDeadlineWithoutWrap()
{
    const uint32_t deadline = MillisDeadline::after(1000, 500);
    assert(deadline == 1500);
    assert(MillisDeadline::pending(1000, deadline));
    assert(MillisDeadline::pending(1499, deadline));
    assert(!MillisDeadline::pending(1500, deadline));
    assert(!MillisDeadline::pending(2000, deadline));
}

/**
 * Verifies that a deadline set shortly before `millis()` wraps still expires
 * after the wrap instead of blocking for another 49.7 days.
 */
void testDeadlineSetBeforeWrapExpiresAfterWrap()
{
    const uint32_t now = UINT32_MAX - 99;
    const uint32_t deadline = MillisDeadline::after(now, 60000);
    assert(MillisDeadline::pending(now, deadline));
    assert(MillisDeadline::pending(UINT32_MAX, deadline));
    assert(MillisDeadline::pending(10, deadline));
    assert(!MillisDeadline::pending(deadline, deadline));
    assert(!MillisDeadline::pending(deadline + 5000, deadline));
}

/**
 * Verifies that a clock that is still just below the wrap does not treat a
 * deadline that already wrapped past 0 as expired.
 */
void testWrappedDeadlineIsPendingBeforeWrap()
{
    const uint32_t now = UINT32_MAX - 10;
    const uint32_t deadline = MillisDeadline::after(now, 100);
    assert(deadline < now);
    assert(MillisDeadline::pending(now, deadline));
}

/**
 * Verifies that 0 means "no deadline" and that `after()` never produces 0.
 */
void testZeroIsReservedForNoDeadline()
{
    assert(!MillisDeadline::pending(0, 0));
    assert(!MillisDeadline::pending(12345, 0));
    const uint32_t deadline = MillisDeadline::after(UINT32_MAX - 99, 100);
    assert(deadline == 1);
    assert(MillisDeadline::pending(UINT32_MAX, deadline));
    assert(!MillisDeadline::pending(1, deadline));
}
} // namespace

/**
 * Runs all MillisDeadline tests.
 *
 * @return 0 when every assertion passes.
 */
int main()
{
    testDeadlineWithoutWrap();
    testDeadlineSetBeforeWrapExpiresAfterWrap();
    testWrappedDeadlineIsPendingBeforeWrap();
    testZeroIsReservedForNoDeadline();
    std::cout << "millis_deadline_test passed\n";
    return 0;
}
