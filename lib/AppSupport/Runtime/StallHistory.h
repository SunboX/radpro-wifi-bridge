/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>

namespace StallRecorder
{
/** Main-loop section that was running when a sample was taken. */
enum class Stage : uint8_t
{
    Start, Update, TimeSync, UsbStart, Poll, UsbCommands, Settings, Wifi, Http,
    Mqtt, OpenSenseMap, GmcMap, Radmon, OpenRadiation, Safecast, Recovery, Idle,
    // Append only. Stage values are stored in flash in existing incident records.
    MqttConnect, MqttStatus, MqttLoop, MqttWrite, MqttClose
};

/** How an incident ended. Stored in flash; append only. */
enum class Outcome : uint8_t { Observing, Recovered, UsbWatchdog, Suspended };

// Fixed-size records, with no pointers, credentials, or detector payloads.
// Except uptimeMs and maxMqttServiceGapMs, the millisecond fields are ages
// at uptimeMs.
struct Sample
{
    uint32_t uptimeMs, stageMs, pollMs, replyMs;
    uint32_t txStartMs, txEndMs, rxMs, txAttempts, txCompleted, txErrors, rxPackets;
    int32_t lastTxError;
    uint32_t generation, freeHeap;
    Stage stage;
    uint8_t command;
    bool usbConnected, wifiConnected, dnsPending, havePoll, haveReply;
    uint8_t wifiDisconnectReason;
    uint32_t wifiDisconnects, lastWifiDisconnectAgeMs;
    uint32_t mqttServiceAgeMs, maxMqttServiceGapMs;
    int8_t mqttState;
    bool haveMqttService;
};

/** One stall, with the sample that opened it and the sample that closed it. */
struct Incident
{
    uint32_t bootId, startedUtc;
    Sample first, last;
    Outcome outcome;
};

/** Ring buffer of the latest incidents, persisted byte-for-byte in NVS. */
struct History
{
    static constexpr uint8_t capacity = 3;
    uint8_t version = 1, next = 0, count = 0;
    Incident records[capacity]{};

    /**
     * Checks a history restored from flash.
     *
     * @return true when the version and ring indices are usable.
     */
    bool valid() const
    {
        return version == 1 && next < capacity && count <= capacity;
    }

    /**
     * Returns the slot of the most recently started incident.
     *
     * @return Index into records. Only meaningful when count > 0.
     */
    uint8_t newest() const
    {
        return (next + capacity - 1) % capacity;
    }

    /**
     * Opens a new incident in the next slot, overwriting the oldest when full.
     *
     * @param bootId Boot the incident belongs to.
     * @param utc Wall-clock start in Unix seconds, or 0 when the clock is not set.
     * @param sample Sample that opened the incident; also the initial last sample.
     */
    void start(uint32_t bootId, uint32_t utc, const Sample &sample)
    {
        records[next] = {bootId, utc, sample, sample, Outcome::Observing};
        next = (next + 1) % capacity;
        if (count < capacity)
        {
            ++count;
        }
    }
};

// The sampler and the reboot path share this state machine. A restored record
// belongs to its original boot and is never implicitly closed on the next one.
// Not synchronized; StallRecorder serializes calls with its history mutex.
class Monitor
{
public:
    History history;
    static constexpr uint32_t thresholdMs = 30000;

    /**
     * Feeds one sample into the incident state machine.
     *
     * Opens an incident while polling is armed and the detector is silent
     * (no reply for thresholdMs and three poll intervals) or the loop is
     * blocked (stage and poll both older than thresholdMs and one interval).
     * Closes the open incident as Recovered once a new reply arrived and
     * neither condition holds, or as Suspended when polling is no longer
     * armed. A reboot sample always records an incident closed as UsbWatchdog
     * and makes every later call a no-op.
     *
     * @param bootId Current boot ID.
     * @param utc Wall-clock time in Unix seconds, or 0 when unknown.
     * @param sample Current sample.
     * @param armed Whether polling runs and the detector has replied since.
     * @param intervalMs Poll interval in milliseconds.
     * @param reboot true right before a USB watchdog restart.
     * @return true when history changed and should be persisted.
     */
    bool observe(uint32_t bootId, uint32_t utc, const Sample &sample, bool armed,
                 uint32_t intervalMs, bool reboot = false)
    {
        if (restarting_)
        {
            return false;
        }
        // 64-bit so that three long poll intervals cannot overflow.
        const uint64_t silenceLimit = uint64_t(intervalMs) * 3;
        const bool silent = sample.replyMs >= thresholdMs && sample.replyMs >= silenceLimit;
        const bool blocked = sample.stageMs >= thresholdMs && sample.pollMs >= thresholdMs &&
                             sample.pollMs >= intervalMs;
        if (!active_)
        {
            if (!reboot && (!armed || (!silent && !blocked)))
            {
                return false;
            }
            history.start(bootId, utc, sample);
            if (!reboot)
            {
                active_ = true;
                return true;
            }
        }
        Incident &incident = history.records[history.newest()];
        if (armed && !reboot)
        {
            // Scheduling another poll isn't proof that the detector replied.
            const bool sameReply = sample.uptimeMs - sample.replyMs == incident.first.uptimeMs - incident.first.replyMs;
            if (silent || blocked || !sample.haveReply || sameReply)
            {
                return false;
            }
        }
        incident.last = sample;
        incident.outcome = reboot ? Outcome::UsbWatchdog : armed ? Outcome::Recovered : Outcome::Suspended;
        active_ = false;
        restarting_ = reboot;
        return true;
    }
private:
    bool active_ = false, restarting_ = false;
};
}
