// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>

#include "UsbRecoveryPolicy.h"

namespace
{
/** No restart until the USB device has been gone for at least the 15 s grace period, and none without a disconnect timestamp. */
void testRequiresDisconnectGracePeriod()
{
    assert(!UsbRecoveryPolicy::shouldRestart(1000, 0, 0, true, false));
    assert(!UsbRecoveryPolicy::shouldRestart(14999, 1, 0, true, false));
    assert(UsbRecoveryPolicy::shouldRestart(15000, 0, 0, true, false) == false);
    assert(UsbRecoveryPolicy::shouldRestart(16000, 1000, 0, true, false));
}

/** After a previous restart, the next one waits for the restart interval to elapse. */
void testRespectsRestartInterval()
{
    const unsigned long disconnectedSince = 1000;
    assert(!UsbRecoveryPolicy::shouldRestart(20000, disconnectedSince, 10000, true, false));
    assert(!UsbRecoveryPolicy::shouldRestart(39999, disconnectedSince, 10000, true, false));
    assert(UsbRecoveryPolicy::shouldRestart(40000, disconnectedSince, 10000, true, false));
}

/** A blocking restart is never requested when no USB device was ever observed. */
void testBlockingRestartRequiresAnObservedUsbDevice()
{
    assert(!UsbRecoveryPolicy::shouldRestart(60000, 1000, 0, false, false));
}

/** Background recovery also requires an observed USB device before restarting. */
void testBackgroundRestartStillRequiresAnObservedUsbDevice()
{
    assert(!UsbRecoveryPolicy::shouldRestart(60000, 1000, 0, false, true));
    assert(UsbRecoveryPolicy::shouldRestart(60000, 1000, 0, true, true));
}

/** A device first seen late gets its own 15 s opening grace period counted from its ready time; after it disappears the normal disconnect policy applies. */
void testLateAttachGetsItsOwnOpeningGracePeriod()
{
    // USB has been absent since boot, but was observed only just now.
    constexpr unsigned long readyAt = 120250;
    assert(!UsbRecoveryPolicy::shouldRestart(120000, 1000, 0, true, true, readyAt));
    assert(!UsbRecoveryPolicy::shouldRestart(135249, 1000, 0, true, true, readyAt));
    assert(UsbRecoveryPolicy::shouldRestart(135250, 1000, 0, true, true, readyAt));
    // Once the device is gone, the original disconnect/retry policy applies.
    assert(UsbRecoveryPolicy::shouldRestart(160000, 140000, 0, true, true, 0));
}
} // namespace

/**
 * Runs the USB recovery policy tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testRequiresDisconnectGracePeriod();
    testRespectsRestartInterval();
    testBlockingRestartRequiresAnObservedUsbDevice();
    testBackgroundRestartStillRequiresAnObservedUsbDevice();
    testLateAttachGetsItsOwnOpeningGracePeriod();
    std::cout << "usb recovery policy tests passed\n";
    return 0;
}
