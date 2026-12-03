// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cstdint>
#include <mutex>
#include "UsbAttachDelayPolicy.h"

/**
 * Tracks real detector responses, independently of USB attach/host restart events.
 *
 * Decides when the bridge must restart because an armed detector stopped
 * answering telemetry. Hardware independent (covered by
 * `usb_recovery_watchdog_test`). All methods take an internal mutex:
 * recordResponse() runs on the USB CDC task (via the DeviceManager result
 * handler), the others on the Arduino loop task. Timestamps are `millis()`
 * values truncated to uint32_t; elapsed times are wraparound-safe.
 */
class UsbRecoveryWatchdog
{
public:
    /** Result of check(). */
    enum class Action { None, WaitForTelemetry, RetryPoll, Restart };

    /**
     * Records that the main loop serviced detector polling and tracks the
     * longest gap between two services, so check() can tell a blocked
     * application from a silent detector.
     *
     * @param now Current `millis()` timestamp (ms).
     */
    void recordPollService(uint32_t now)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (havePollService_ && now - lastPollServiceMs_ > longestPollGapMs_)
        {
            longestPollGapMs_ = now - lastPollServiceMs_;
        }
        lastPollServiceMs_ = now;
        havePollService_ = true;
    }

    /**
     * Records a detector telemetry reply and arms the watchdog.
     *
     * @param now `millis()` timestamp of the reply (ms).
     * @return True when this reply armed a previously unarmed watchdog.
     */
    bool recordResponse(uint32_t now)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool firstResponse = !armed_;
        armed_ = true;
        lastResponseMs_ = now;
        waitingForTelemetry_ = false;
        return firstResponse;
    }

    /** Disarms the watchdog and forgets the poll history, e.g. during firmware updates. */
    void reset()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        armed_ = false;
        waitingForTelemetry_ = false;
        havePollService_ = false;
        longestPollGapMs_ = 0;
    }

    /**
     * Computes the restart timeout: the configured timeout, raised to three
     * read intervals when polling is slower.
     *
     * @param timeoutSeconds Configured USB recovery timeout (s); 0 disables the
     *                       watchdog. Valid values are 0 or 60..3600.
     * @param readIntervalMs Detector read interval (ms).
     * @return Timeout in ms, or 0 when disabled or when three read intervals
     *         would not fit the signed 32-bit elapsed-time range.
     */
    static uint32_t effectiveTimeoutMs(uint32_t timeoutSeconds, uint32_t readIntervalMs)
    {
        if (!timeoutSeconds)
        {
            return 0;
        }
        // Never reboot a healthy detector just because it is polled slowly.
        const uint64_t pollGraceMs = static_cast<uint64_t>(readIntervalMs) * 3;
        // check() compares elapsed time as int32_t; larger timeouts cannot be represented.
        if (pollGraceMs >= 0x80000000ULL)
        {
            return 0;
        }
        const uint32_t configuredMs = timeoutSeconds * 1000;
        return pollGraceMs > configuredMs ? static_cast<uint32_t>(pollGraceMs) : configuredMs;
    }

    /**
     * Evaluates the watchdog once per main loop iteration. Returns None while
     * disabled, updating, unarmed or within the timeout since the last reply.
     * After the timeout, a just-attached detector gets WaitForTelemetry and a
     * connected detector whose polling was stalled gets one RetryPoll; either
     * starts a grace period of UsbAttachDelayPolicy::kOpeningGraceMs (15000 ms)
     * before Restart is returned.
     *
     * @param now                Current `millis()` timestamp (ms).
     * @param timeoutMs          Effective timeout from effectiveTimeoutMs() (ms); 0 disables.
     * @param updateInProgress   True while a bridge OTA or detector update owns
     *                           USB; disarms the watchdog.
     * @param observationReadyAt `millis()` when the last attached device becomes
     *                           ready to open; 0 when none is pending.
     * @param usbConnected       True while the detector is connected. Defaults to false.
     * @return Action the caller must take; Restart means reboot the bridge.
     */
    Action check(uint32_t now, uint32_t timeoutMs, bool updateInProgress, uint32_t observationReadyAt,
                 bool usbConnected = false)
    {
        // USB records replies on the CDC task while the main task checks the timeout.
        std::lock_guard<std::mutex> lock(mutex_);
        const bool missedPolls = havePollService_ &&
            (now - lastPollServiceMs_ >= timeoutMs || longestPollGapMs_ >= timeoutMs);
        longestPollGapMs_ = 0;
        if (!timeoutMs || updateInProgress)
        {
            armed_ = false;
            waitingForTelemetry_ = false;
            havePollService_ = false;
            return Action::None;
        }
        // A reply can arrive just after the main task sampled 'now'.
        if (!armed_ || static_cast<int32_t>(now - lastResponseMs_) < static_cast<int32_t>(timeoutMs))
        {
            return Action::None;
        }

        const bool justAttached = UsbAttachDelayPolicy::inOpeningGrace(now, observationReadyAt);
        if (!waitingForTelemetry_ && (justAttached || (usbConnected && missedPolls)))
        {
            waitingForTelemetry_ = true;
            graceStartedMs_ = now;
            // A blocked application can miss the entire polling window. Give a
            // connected detector one real request before deciding it is silent.
            return justAttached ? Action::WaitForTelemetry : Action::RetryPoll;
        }
        if (waitingForTelemetry_ && now - graceStartedMs_ < UsbAttachDelayPolicy::kOpeningGraceMs)
        {
            return Action::None;
        }
        return Action::Restart;
    }

private:
    std::mutex mutex_;
    bool armed_ = false;
    bool waitingForTelemetry_ = false;
    uint32_t lastResponseMs_ = 0;
    uint32_t graceStartedMs_ = 0;
    bool havePollService_ = false;
    uint32_t lastPollServiceMs_ = 0;
    uint32_t longestPollGapMs_ = 0;
};
