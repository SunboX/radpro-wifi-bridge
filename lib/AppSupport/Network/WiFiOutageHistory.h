/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "ConfigPortal/WiFiReconnectPolicy.h"

#include <cstddef>
#include <cstdint>
#include <cstdio>

// Hardware-independent record of Wi-Fi station outages for `/bridge.json` (covered by
// wifi_outage_history_test.cpp). WiFiOutageRecorder persists History byte-for-byte in NVS, so the record of
// an outage survives the power cycle that often ends it. Uptimes are millis() values of the boot that
// recorded them; durations use unsigned subtraction and stay correct across the 32-bit wraparound.
namespace WiFiOutage
{
/** How an outage ended. Stored in flash; append only. */
enum class Outcome : uint8_t
{
    Ongoing,    ///< Still offline in the boot that recorded it.
    Recovered,  ///< The station got an IP address again.
    Interrupted ///< The bridge restarted (reset, power loss) before the station recovered.
};

/** One outage: from the first disconnect event until an IP address was obtained again. */
struct Record
{
    uint32_t bootId;            ///< Boot that recorded the outage.
    uint32_t startedUtc;        ///< Wall clock at the first disconnect in Unix seconds; 0 when the clock was not set.
    uint32_t startedUptimeMs;   ///< millis() at the first disconnect.
    uint32_t lastEventUptimeMs; ///< millis() at the latest disconnect, attempt, offline observation, or recovery.
    uint32_t durationMs;        ///< Recovered: time offline. Interrupted: time until the last event. Ongoing: 0.
    uint16_t disconnects;       ///< Disconnect events, saturating at 65535.
    uint16_t localLeaves;       ///< Disconnects the bridge caused itself (DisconnectClass::LocalLeave).
    uint16_t authFailures;      ///< Disconnects classified as Authentication.
    uint16_t linkFailures;      ///< Disconnects classified as Link.
    uint16_t reconnectAttempts; ///< Reconnect requests issued by the bridge.
    uint8_t firstReason;        ///< ESP-IDF reason that started the outage.
    uint8_t lastReason;         ///< Latest ESP-IDF reason.
    uint8_t lastFailureReason;  ///< Latest reason that was not a LocalLeave; 0 if none was seen.
    Outcome outcome;
};

/** Ring buffer of the latest outages, persisted byte-for-byte in NVS. */
struct History
{
    static constexpr uint8_t capacity = 4;
    static constexpr uint8_t currentVersion = 1;
    uint8_t version = currentVersion, next = 0, count = 0;
    Record records[capacity]{};

    /**
     * Checks a history restored from flash.
     *
     * @return true when the version and ring indices are usable.
     */
    bool valid() const
    {
        return version == currentVersion && next < capacity && count <= capacity;
    }

    /**
     * Returns the slot of the most recently started outage.
     *
     * @return Index into records. Only meaningful when count > 0.
     */
    uint8_t newest() const
    {
        return (next + capacity - 1) % capacity;
    }

    /**
     * Returns an outage in chronological order.
     *
     * @param index 0 for the oldest stored outage, count - 1 for the newest. Must be below count.
     * @return The record.
     */
    const Record &at(uint8_t index) const
    {
        return records[(next + capacity - count + index) % capacity];
    }
};

/**
 * Increments a counter without wrapping.
 *
 * @param counter Counter to increment in place; stays at 65535 once reached.
 */
inline void saturatingIncrement(uint16_t &counter)
{
    if (counter < UINT16_MAX)
    {
        ++counter;
    }
}

/**
 * Outage state machine. Not synchronized; WiFiOutageRecorder serializes calls with a spinlock.
 *
 * Each mutator returns whether the change should be written to flash immediately (an outage opened,
 * closed, or was found interrupted). Counter updates of an ongoing outage return false; the recorder
 * persists them periodically instead to limit flash wear.
 */
class Tracker
{
public:
    History history;

    /**
     * Adopts a history restored from flash at boot.
     *
     * An outage still marked Ongoing belongs to an earlier boot that ended before the station recovered,
     * so it is closed as Interrupted with the time until its last recorded event.
     *
     * @param saved History read from NVS; ignored when not valid().
     * @return true when an outage was closed as Interrupted (the history should be saved).
     */
    bool restore(const History &saved)
    {
        if (!saved.valid())
        {
            return false;
        }
        history = saved;
        open_ = false;
        if (history.count == 0)
        {
            return false;
        }
        Record &newest = history.records[history.newest()];
        if (newest.outcome != Outcome::Ongoing)
        {
            return false;
        }
        newest.outcome = Outcome::Interrupted;
        newest.durationMs = newest.lastEventUptimeMs - newest.startedUptimeMs;
        return true;
    }

    /**
     * Records a station disconnect event. Opens a new outage when none is open, overwriting the oldest
     * record when the ring is full.
     *
     * @param bootId Current boot ID.
     * @param utc Wall clock in Unix seconds, or 0 when unknown.
     * @param uptimeMs Current millis().
     * @param reason ESP-IDF `wifi_err_reason_t` value.
     * @return true when a new outage was opened.
     */
    bool disconnected(uint32_t bootId, uint32_t utc, uint32_t uptimeMs, uint8_t reason)
    {
        const bool opened = !open_;
        if (opened)
        {
            Record fresh{};
            fresh.bootId = bootId;
            fresh.startedUtc = utc;
            fresh.startedUptimeMs = uptimeMs;
            fresh.firstReason = reason;
            fresh.outcome = Outcome::Ongoing;
            history.records[history.next] = fresh;
            history.next = (history.next + 1) % History::capacity;
            if (history.count < History::capacity)
            {
                ++history.count;
            }
            open_ = true;
        }
        Record &record = current();
        record.lastEventUptimeMs = uptimeMs;
        record.lastReason = reason;
        saturatingIncrement(record.disconnects);
        switch (WiFiReconnectPolicy::classifyDisconnect(reason))
        {
        case WiFiReconnectPolicy::DisconnectClass::LocalLeave:
            saturatingIncrement(record.localLeaves);
            break;
        case WiFiReconnectPolicy::DisconnectClass::Authentication:
            saturatingIncrement(record.authFailures);
            record.lastFailureReason = reason;
            break;
        case WiFiReconnectPolicy::DisconnectClass::Link:
            saturatingIncrement(record.linkFailures);
            record.lastFailureReason = reason;
            break;
        }
        return opened;
    }

    /**
     * Counts a reconnect request of the bridge. Ignored while no outage is open (for example the gateway
     * monitor forcing a reconnect on a still-associated link; its own disconnect event opens the outage).
     *
     * @param uptimeMs Current millis().
     * @return Always false: attempts are persisted periodically.
     */
    bool reconnectAttempted(uint32_t uptimeMs)
    {
        if (!open_)
        {
            return false;
        }
        Record &record = current();
        saturatingIncrement(record.reconnectAttempts);
        record.lastEventUptimeMs = uptimeMs;
        return false;
    }

    /**
     * Notes that the station is still offline, so an outage that ends in a restart reports how long it
     * lasted even when no further Wi-Fi event arrived. Ignored while no outage is open.
     *
     * @param uptimeMs Current millis().
     * @return Always false: observations are persisted periodically.
     */
    bool observedOffline(uint32_t uptimeMs)
    {
        if (open_)
        {
            current().lastEventUptimeMs = uptimeMs;
        }
        return false;
    }

    /**
     * Records that the station obtained an IP address and closes the open outage.
     *
     * @param uptimeMs Current millis().
     * @param closed Receives a copy of the closed record when the function returns true; untouched otherwise.
     * @return true when an outage was closed.
     */
    bool recovered(uint32_t uptimeMs, Record &closed)
    {
        if (!open_)
        {
            return false;
        }
        Record &record = current();
        record.lastEventUptimeMs = uptimeMs;
        record.durationMs = uptimeMs - record.startedUptimeMs;
        record.outcome = Outcome::Recovered;
        open_ = false;
        closed = record;
        return true;
    }

    /** @return true while an outage of the current boot is open. */
    bool open() const
    {
        return open_;
    }

private:
    /** @return The newest record, which is the open outage while open_ is true. */
    Record &current()
    {
        return history.records[history.newest()];
    }

    bool open_ = false;
};

/** Buffer size that holds the longest formatSummary() text, including the terminating NUL. */
constexpr size_t kSummaryBufferSize = 144;

/**
 * Formats a one-line summary of an outage for the log. Contains no SSID, address, or credentials.
 *
 * Example: `after 133 s: disconnects=14 (own=1 auth=6 link=7) reconnectAttempts=13 firstReason=8
 * lastFailureReason=39`. Reasons are ESP-IDF `wifi_err_reason_t` values.
 *
 * @param record Outage to describe; durationMs is printed in whole seconds.
 * @param buffer Receives the NUL-terminated text. Must not be null.
 * @param size Size of @p buffer in bytes; kSummaryBufferSize always fits, a smaller buffer truncates.
 * @return Length of the complete text without the NUL, as snprintf() reports it; 0 if formatting failed.
 */
inline size_t formatSummary(const Record &record, char *buffer, size_t size)
{
    const int written = snprintf(buffer, size,
                                 "after %lu s: disconnects=%u (own=%u auth=%u link=%u) reconnectAttempts=%u "
                                 "firstReason=%u lastFailureReason=%u",
                                 static_cast<unsigned long>(record.durationMs / 1000),
                                 static_cast<unsigned>(record.disconnects),
                                 static_cast<unsigned>(record.localLeaves),
                                 static_cast<unsigned>(record.authFailures),
                                 static_cast<unsigned>(record.linkFailures),
                                 static_cast<unsigned>(record.reconnectAttempts),
                                 static_cast<unsigned>(record.firstReason),
                                 static_cast<unsigned>(record.lastFailureReason));
    return written > 0 ? static_cast<size_t>(written) : 0;
}

/**
 * Returns the JSON name of an outcome.
 *
 * @param outcome Outcome to name.
 * @return Static string; `unknown` for values outside the enum (corrupt flash).
 */
inline const char *outcomeName(Outcome outcome)
{
    switch (outcome)
    {
    case Outcome::Ongoing:
        return "ongoing";
    case Outcome::Recovered:
        return "recovered";
    case Outcome::Interrupted:
        return "interrupted by restart";
    }
    return "unknown";
}
} // namespace WiFiOutage
