/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include "UsbAttachDelayPolicy.h"

/**
 * Hardware-independent decision whether the bridge should restart the USB host
 * after the detector has been disconnected for too long. Covered by
 * `usb_recovery_policy_test`; the caller (`loop()` in main.cpp) owns the timestamps.
 */
namespace UsbRecoveryPolicy
{
/** Minimum time a disconnect must last before a USB host restart is considered (ms). */
constexpr unsigned long kDisconnectGraceMs = 15000UL;
/** Minimum spacing between two USB host restart attempts (ms). */
constexpr unsigned long kRestartIntervalMs = 30000UL;

/**
 * Decides whether a disconnected USB detector justifies a USB host restart now.
 *
 * All elapsed times are computed as `now - start` and interpreted as a signed
 * difference, so the decision stays correct across the 49.7-day `millis()`
 * wraparound as long as each interval is shorter than ~24.8 days.
 *
 * Pure function without side effects; safe to call from any task.
 *
 * @param now                     Current `millis()` timestamp (ms).
 * @param disconnectedSinceMs     `millis()` when the disconnect was first seen;
 *                                0 means "not disconnected" and never restarts.
 * @param lastRestartAttemptMs    `millis()` of the previous restart request; 0 means
 *                                no restart has been attempted yet.
 * @param usbDeviceObserved       True once the USB host has seen any device since
 *                                boot. Without one there is nothing to recover.
 * @param restartRunsInBackground Unused; kept for call-site compatibility.
 * @param observationReadyAtMs    `millis()` when the most recently attached device
 *                                becomes ready to open (see UsbAttachDelayPolicy);
 *                                0 when no attach is pending. Defaults to 0.
 * @return True when the disconnect has lasted at least kDisconnectGraceMs, the
 *         last attempt is at least kRestartIntervalMs old, and a freshly attached
 *         device is not still inside its opening grace period.
 */
inline bool shouldRestart(unsigned long now,
                          unsigned long disconnectedSinceMs,
                          unsigned long lastRestartAttemptMs,
                          bool usbDeviceObserved,
                          bool restartRunsInBackground,
                          unsigned long observationReadyAtMs = 0)
{
    (void)restartRunsInBackground;

    if (!usbDeviceObserved)
    {
        return false;
    }

    if (disconnectedSinceMs == 0)
    {
        return false;
    }

    // A detector plugged in long after boot still needs time to finish opening.
    if (UsbAttachDelayPolicy::inOpeningGrace(now, observationReadyAtMs))
    {
        return false;
    }

    // Signed difference: wraparound-safe elapsed time since the disconnect.
    if (static_cast<long>(now - disconnectedSinceMs) < static_cast<long>(kDisconnectGraceMs))
    {
        return false;
    }

    if (lastRestartAttemptMs != 0 &&
        static_cast<long>(now - lastRestartAttemptMs) < static_cast<long>(kRestartIntervalMs))
    {
        return false;
    }

    return true;
}
} // namespace UsbRecoveryPolicy
