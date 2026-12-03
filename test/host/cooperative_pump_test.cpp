// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>

#include "Runtime/CooperativePump.h"

namespace
{
/** Number of testCallback() invocations since the last reset. */
int callbackHits = 0;

/** Pump callback that counts its invocations in callbackHits. */
void testCallback()
{
    ++callbackHits;
}

/** service() invokes the registered callback once. */
void testRegisteredCallbackRuns()
{
    callbackHits = 0;
    CooperativePump::setCallback(&testCallback);
    CooperativePump::service();
    assert(callbackHits == 1);
}

/** After clearCallback(), service() no longer invokes the old callback. */
void testClearingCallbackStopsInvocations()
{
    callbackHits = 0;
    CooperativePump::setCallback(&testCallback);
    CooperativePump::clearCallback();
    CooperativePump::service();
    assert(callbackHits == 0);
}
} // namespace

/**
 * Runs the cooperative pump tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testRegisteredCallbackRuns();
    testClearingCallbackStopsInvocations();
    std::cout << "cooperative pump tests passed\n";
    return 0;
}
