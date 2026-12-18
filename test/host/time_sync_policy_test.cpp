// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include "Time/TimeSyncPolicy.h"

using TimeSyncPolicy::isClockUsable;
using TimeSyncPolicy::kMinValidEpoch;
using TimeSyncPolicy::kRetryMs;
using TimeSyncPolicy::nextNtpAction;
using TimeSyncPolicy::NtpAction;

/** Verifies the limit between an unset clock and a plausible time. */
static void testClockUsable()
{
    assert(!isClockUsable(0));
    assert(!isClockUsable(kMinValidEpoch - 1));
    assert(isClockUsable(kMinValidEpoch));
}

/** Verifies that NTP starts once Wi-Fi is up, also when the RTC kept a plausible clock across a software reset. */
static void testStart()
{
    assert(nextNtpAction(false, false, false, false, 0) == NtpAction::None);
    assert(nextNtpAction(true, false, false, false, 0) == NtpAction::Start);
    assert(nextNtpAction(true, false, false, true, 0) == NtpAction::Start);
    // The time since the last request has no meaning before the first one.
    assert(nextNtpAction(true, false, false, true, UINT32_MAX) == NtpAction::Start);
}

/** Verifies that only an unusable clock restarts the client and that the interval survives the millis() wraparound. */
static void testRestart()
{
    assert(nextNtpAction(true, true, false, false, kRetryMs - 1) == NtpAction::None);
    assert(nextNtpAction(true, true, false, false, kRetryMs) == NtpAction::Restart);
    assert(nextNtpAction(false, true, false, false, kRetryMs) == NtpAction::None);
    // With a usable clock lwIP keeps asking by itself; a network without NTP must not cause a restart loop.
    assert(nextNtpAction(true, true, false, true, 100 * kRetryMs) == NtpAction::None);

    const uint32_t startedMs = UINT32_MAX - 999;
    const uint32_t beforeMs = startedMs + kRetryMs - 1;
    const uint32_t dueMs = startedMs + kRetryMs;
    assert(dueMs < startedMs);
    assert(nextNtpAction(true, true, false, false, beforeMs - startedMs) == NtpAction::None);
    assert(nextNtpAction(true, true, false, false, dueMs - startedMs) == NtpAction::Restart);
}

/** Verifies that the client is left alone after the first answer. */
static void testAnswered()
{
    assert(nextNtpAction(true, true, true, true, 100 * kRetryMs) == NtpAction::None);
    assert(nextNtpAction(true, true, true, false, 100 * kRetryMs) == NtpAction::None);
}

/**
 * Runs the NTP decision checks.
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    testClockUsable();
    testStart();
    testRestart();
    testAnswered();
    return 0;
}
