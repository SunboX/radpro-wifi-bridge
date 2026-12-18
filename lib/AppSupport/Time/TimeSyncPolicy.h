/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>
#include <ctime>

// Hardware-independent decisions of TimeSync (covered by time_sync_policy_test.cpp).
//
// "Usable" and "answered" are separate on purpose. The RTC keeps the clock across a software reset, so the
// bridge can start its services at once and without Internet access. But the RTC runs from the internal RC
// oscillator, whose error adds up to several minutes within days. A usable clock is therefore no reason to
// skip NTP: only an NTP answer makes the time correct.
namespace TimeSyncPolicy
{
constexpr time_t kMinValidEpoch = 1704067200; ///< 2024-01-01; an unset clock starts at 1970.
constexpr uint32_t kRetryMs = 10000;          ///< Time between NTP restarts while the clock is unusable.

/** What TimeSync has to do with the SNTP client in this loop pass. */
enum class NtpAction : uint8_t
{
    None,   ///< Leave the SNTP client alone.
    Start,  ///< Configure and start it for the first time.
    Restart ///< Start it again because the clock is still unusable.
};

/**
 * Reports whether the clock holds a plausible time, from NTP or kept by the RTC across a reset.
 *
 * @param now System clock in Unix seconds.
 * @return true from 2024-01-01 on.
 */
constexpr bool isClockUsable(time_t now)
{
    return now >= kMinValidEpoch;
}

/**
 * Chooses the next SNTP step.
 *
 * The client is started once per boot as soon as Wi-Fi is up, whatever the clock reads. Afterwards lwIP repeats
 * unanswered requests by itself; only an unusable clock, which holds back the start of the detector connection,
 * justifies restarting the client.
 *
 * @param wifiConnected Whether the Wi-Fi station is connected.
 * @param started Whether the SNTP client was started since boot.
 * @param answered Whether an NTP server has answered since boot.
 * @param clockUsable Result of isClockUsable() for the current time.
 * @param sinceRequestMs Milliseconds since the last start or restart, computed as now - start in unsigned
 *     arithmetic so that it stays correct across the millis() wraparound.
 * @return Step to take now.
 */
constexpr NtpAction nextNtpAction(bool wifiConnected, bool started, bool answered, bool clockUsable, uint32_t sinceRequestMs)
{
    if (!wifiConnected || answered)
    {
        return NtpAction::None;
    }
    if (!started)
    {
        return NtpAction::Start;
    }
    return !clockUsable && sinceRequestMs >= kRetryMs ? NtpAction::Restart : NtpAction::None;
}
} // namespace TimeSyncPolicy
