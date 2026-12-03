/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <cstdlib>
#include "DeviceManager.h"

/** Detector activity fault, in decreasing priority. */
enum class DeviceActivityFault
{
    None,
    PowerOff,
    StalePulseCount,
    TelemetryTimeout
};

/**
 * Hardware-independent detector health tracker fed with DeviceManager command
 * results. Detects a powered-off detector, a tube pulse count that stops
 * advancing, and telemetry that keeps failing. Elapsed times use unsigned
 * `now - start` arithmetic and are wraparound-safe.
 *
 * Not synchronized. main.cpp feeds it from the DeviceManager result handler
 * (USB CDC task or Arduino loop task) and evaluates it on the Arduino loop task.
 */
class DeviceActivityMonitor
{
public:
    /** Default time without a pulse-count change before StalePulseCount (ms). */
    static constexpr uint32_t kDefaultStalePulseTimeoutMs = 120000;
    /** Default time since the last telemetry success before TelemetryTimeout (ms). */
    static constexpr uint32_t kDefaultMissingTelemetryTimeoutMs = 15000;

    /** Clears all faults and history, e.g. after a USB disconnect. Keeps the timeouts. */
    void reset()
    {
        powerOff_ = false;
        stalePulseCount_ = false;
        telemetryTimeout_ = false;
        havePulseCount_ = false;
        haveTelemetry_ = false;
        consecutiveTelemetryFailures_ = 0;
        lastPulseCount_ = 0;
        lastPulseChangedMs_ = 0;
        lastTelemetrySuccessMs_ = 0;
    }

    /**
     * @param timeoutMs Time without a pulse-count change that raises
     *                  StalePulseCount (ms); 0 disables the check.
     */
    void setStalePulseTimeoutMs(uint32_t timeoutMs)
    {
        stalePulseTimeoutMs_ = timeoutMs;
    }

    /**
     * @param timeoutMs Minimum time since the last telemetry success before
     *                  repeated failures raise TelemetryTimeout (ms); 0 disables
     *                  the check.
     */
    void setMissingTelemetryTimeoutMs(uint32_t timeoutMs)
    {
        missingTelemetryTimeoutMs_ = timeoutMs;
    }

    /**
     * Updates the fault state from one command result. Telemetry types are
     * DevicePower, DeviceBatteryVoltage, TubePulseCount and TubeRate. Two or
     * more consecutive telemetry failures at least the missing-telemetry
     * timeout after the last success raise TelemetryTimeout; any telemetry
     * success clears it. `devicePower` "0" raises PowerOff; "1" clears all
     * faults and restarts pulse tracking. A changed pulse count clears
     * StalePulseCount.
     *
     * @param type    Result type reported by DeviceManager.
     * @param value   Reply payload (decimal text); ignored on failure.
     * @param success True for a parsed reply, false for a failed command.
     * @param now     Current `millis()` timestamp (ms).
     * @return Highest-priority active fault after the update.
     */
    DeviceActivityFault onCommandResult(DeviceManager::CommandType type,
                                        const String &value,
                                        bool success,
                                        unsigned long now)
    {
        if (!success)
        {
            if (isTelemetryCommand(type))
            {
                ++consecutiveTelemetryFailures_;
                if (haveTelemetry_ && consecutiveTelemetryFailures_ >= 2 &&
                    missingTelemetryTimeoutMs_ > 0 &&
                    static_cast<unsigned long>(now - lastTelemetrySuccessMs_) >= missingTelemetryTimeoutMs_)
                {
                    telemetryTimeout_ = true;
                }
            }
            return evaluate(now);
        }

        if (isTelemetryCommand(type))
        {
            haveTelemetry_ = true;
            consecutiveTelemetryFailures_ = 0;
            lastTelemetrySuccessMs_ = now;
            telemetryTimeout_ = false;
        }

        if (type == DeviceManager::CommandType::DevicePower)
        {
            if (value == "0")
            {
                powerOff_ = true;
            }
            else if (value == "1")
            {
                powerOff_ = false;
                stalePulseCount_ = false;
                telemetryTimeout_ = false;
                havePulseCount_ = false;
                lastPulseCount_ = 0;
                lastPulseChangedMs_ = now;
            }
            return fault();
        }

        if (type == DeviceManager::CommandType::TubePulseCount)
        {
            unsigned long pulseCount = 0;
            if (!parseUnsignedLong(value, pulseCount))
            {
                return evaluate(now);
            }

            if (!havePulseCount_ || pulseCount != lastPulseCount_)
            {
                havePulseCount_ = true;
                lastPulseCount_ = pulseCount;
                lastPulseChangedMs_ = now;
                stalePulseCount_ = false;
            }
            else
            {
                evaluate(now);
            }
        }

        return fault();
    }

    /**
     * Raises StalePulseCount when the pulse count has not changed for the stale
     * timeout while the detector is powered.
     *
     * @param now Current `millis()` timestamp (ms).
     * @return Highest-priority active fault.
     */
    DeviceActivityFault evaluate(unsigned long now)
    {
        if (!powerOff_ && havePulseCount_ && stalePulseTimeoutMs_ > 0 &&
            static_cast<unsigned long>(now - lastPulseChangedMs_) >= stalePulseTimeoutMs_)
        {
            stalePulseCount_ = true;
        }
        return fault();
    }

    /**
     * @return Highest-priority active fault: PowerOff, StalePulseCount,
     *         TelemetryTimeout, or None.
     */
    DeviceActivityFault fault() const
    {
        if (powerOff_)
        {
            return DeviceActivityFault::PowerOff;
        }
        if (stalePulseCount_)
        {
            return DeviceActivityFault::StalePulseCount;
        }
        if (telemetryTimeout_)
        {
            return DeviceActivityFault::TelemetryTimeout;
        }
        return DeviceActivityFault::None;
    }

    /**
     * @return True while any activity fault is active.
     */
    bool hasFault() const
    {
        return fault() != DeviceActivityFault::None;
    }

    /**
     * @param type Result type about to be stored and published.
     * @return True when a fault is active and @p type is a measurement
     *         (TubePulseCount, TubeRate, TubeDoseRate) that must not be published.
     */
    bool shouldSuppressTelemetry(DeviceManager::CommandType type) const
    {
        if (!hasFault())
        {
            return false;
        }

        switch (type)
        {
        case DeviceManager::CommandType::TubePulseCount:
        case DeviceManager::CommandType::TubeRate:
        case DeviceManager::CommandType::TubeDoseRate:
            return true;
        default:
            return false;
        }
    }

private:
    /**
     * @param type Result type.
     * @return True for the periodically polled telemetry types.
     */
    static bool isTelemetryCommand(DeviceManager::CommandType type)
    {
        switch (type)
        {
        case DeviceManager::CommandType::DevicePower:
        case DeviceManager::CommandType::DeviceBatteryVoltage:
        case DeviceManager::CommandType::TubePulseCount:
        case DeviceManager::CommandType::TubeRate:
            return true;
        default:
            return false;
        }
    }

    /**
     * Parses a base-10 unsigned integer that must span the whole string.
     *
     * @param value Text to parse.
     * @param out   Receives the parsed value on success; unchanged on failure.
     * @return False for an empty string or trailing non-digit characters.
     */
    static bool parseUnsignedLong(const String &value, unsigned long &out)
    {
        if (!value.length())
        {
            return false;
        }
        char *end = nullptr;
        unsigned long parsed = std::strtoul(value.c_str(), &end, 10);
        if (!end || *end != '\0')
        {
            return false;
        }
        out = parsed;
        return true;
    }

    bool powerOff_ = false;
    bool stalePulseCount_ = false;
    bool telemetryTimeout_ = false;
    bool havePulseCount_ = false;
    bool haveTelemetry_ = false;
    uint8_t consecutiveTelemetryFailures_ = 0;
    unsigned long lastPulseCount_ = 0;
    unsigned long lastPulseChangedMs_ = 0;
    unsigned long lastTelemetrySuccessMs_ = 0;
    uint32_t stalePulseTimeoutMs_ = kDefaultStalePulseTimeoutMs;
    uint32_t missingTelemetryTimeoutMs_ = kDefaultMissingTelemetryTimeoutMs;
};
