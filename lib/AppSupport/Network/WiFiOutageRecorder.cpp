// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Network/WiFiOutageRecorder.h"

#include <Arduino.h>
#include <Preferences.h>
#include <ctime>
#include <freertos/FreeRTOS.h>

namespace WiFiOutageRecorder
{
namespace
{
constexpr char kStorageName[] = "bridge-wifi";
constexpr char kStorageKey[] = "outages";
constexpr uint32_t kPeriodicSaveIntervalMs = 300000; // counters of an ongoing outage
constexpr uint32_t kSaveRetryIntervalMs = 60000;     // after a failed NVS write
// Before SNTP sync the clock is near 1970; 1704067200 (2024-01-01) marks a set clock, as in StallRecorder.
constexpr time_t kClockSetEpoch = 1704067200;

// tracker, dirty and urgent are guarded by lock. bootId is set in begin() before Wi-Fi starts.
// lastSaveMs, saveFailed and storageErrors belong to the loop task.
portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
WiFiOutage::Tracker tracker;
bool dirty = false;  // history changed since the last successful save
bool urgent = false; // an outage opened or closed; save on the next service()
uint32_t bootId = 0;
uint32_t lastSaveMs = 0;
bool saveFailed = false;
uint32_t storageErrors = 0;

/**
 * Returns the wall clock for a new record.
 *
 * @return Unix seconds, or 0 while the clock is not set.
 */
uint32_t wallClock()
{
    const time_t now = time(nullptr);
    return now >= kClockSetEpoch ? static_cast<uint32_t>(now) : 0;
}

/**
 * Writes a history to NVS.
 *
 * @param history History to store byte-for-byte.
 * @return true when the full record was written.
 */
bool save(const WiFiOutage::History &history)
{
    Preferences prefs;
    const bool ok = prefs.begin(kStorageName, false) &&
                    prefs.putBytes(kStorageKey, &history, sizeof(history)) == sizeof(history);
    prefs.end();
    return ok;
}
}

bool begin(uint32_t currentBoot, WiFiOutage::Record &interrupted)
{
    bootId = currentBoot;
    WiFiOutage::History saved;
    Preferences prefs;
    const bool loaded = prefs.begin(kStorageName, true) && prefs.getBytesLength(kStorageKey) == sizeof(saved) &&
                        prefs.getBytes(kStorageKey, &saved, sizeof(saved)) == sizeof(saved);
    prefs.end();
    if (!loaded)
    {
        return false;
    }
    // Runs before Wi-Fi starts, so no event can race the restore.
    if (!tracker.restore(saved))
    {
        return false;
    }
    interrupted = tracker.history.records[tracker.history.newest()];
    if (!save(tracker.history))
    {
        ++storageErrors;
        saveFailed = true;
        dirty = true;
    }
    lastSaveMs = millis();
    return true;
}

void disconnected(uint8_t reason)
{
    const uint32_t now = millis();
    const uint32_t utc = wallClock();
    portENTER_CRITICAL(&lock);
    if (tracker.disconnected(bootId, utc, now, reason))
    {
        urgent = true;
    }
    dirty = true;
    portEXIT_CRITICAL(&lock);
}

void reconnectAttempted()
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock);
    if (tracker.open())
    {
        tracker.reconnectAttempted(now);
        dirty = true;
    }
    portEXIT_CRITICAL(&lock);
}

bool recovered(WiFiOutage::Record &closed)
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock);
    const bool wasOpen = tracker.recovered(now, closed);
    if (wasOpen)
    {
        urgent = true;
        dirty = true;
    }
    portEXIT_CRITICAL(&lock);
    return wasOpen;
}

void service()
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock);
    // An ongoing outage is saved periodically even without new events, so its length survives a restart.
    const bool pending = dirty || tracker.open();
    const bool immediate = urgent;
    portEXIT_CRITICAL(&lock);
    if (!pending)
    {
        return;
    }
    const uint32_t interval = saveFailed ? kSaveRetryIntervalMs : kPeriodicSaveIntervalMs;
    // An urgent change waits only while a failed write is backing off.
    if (!(immediate && !saveFailed) && now - lastSaveMs < interval)
    {
        return;
    }
    // Copy under the lock and write without it: NVS writes take milliseconds and must not block the
    // Wi-Fi event task. A change that arrives during the write stays dirty for the next call.
    portENTER_CRITICAL(&lock);
    tracker.observedOffline(now);
    const WiFiOutage::History copy = tracker.history;
    dirty = false;
    urgent = false;
    portEXIT_CRITICAL(&lock);
    lastSaveMs = now;
    saveFailed = !save(copy);
    if (saveFailed)
    {
        ++storageErrors;
        portENTER_CRITICAL(&lock);
        dirty = true;
        portEXIT_CRITICAL(&lock);
    }
}

void appendJson(JsonObject target)
{
    const uint32_t now = millis();
    portENTER_CRITICAL(&lock);
    const WiFiOutage::History copy = tracker.history;
    const bool ongoing = tracker.open();
    portEXIT_CRITICAL(&lock);
    target["ongoing"] = ongoing;
    target["storageErrors"] = storageErrors;
    JsonArray out = target["outages"].to<JsonArray>();
    for (uint8_t i = 0; i < copy.count; ++i)
    {
        const WiFiOutage::Record &r = copy.at(i);
        JsonObject item = out.add<JsonObject>();
        item["bootId"] = r.bootId;
        item["currentBoot"] = r.bootId == bootId;
        if (r.startedUtc)
        {
            item["startedEpoch"] = r.startedUtc;
        }
        item["startedUptimeMs"] = r.startedUptimeMs;
        item["outcome"] = WiFiOutage::outcomeName(r.outcome);
        if (r.outcome == WiFiOutage::Outcome::Ongoing)
        {
            item["offlineMs"] = now - r.startedUptimeMs;
        }
        else
        {
            item["durationMs"] = r.durationMs;
        }
        item["firstReason"] = r.firstReason;
        item["lastReason"] = r.lastReason;
        if (r.lastFailureReason)
        {
            item["lastFailureReason"] = r.lastFailureReason;
        }
        item["disconnects"] = r.disconnects;
        item["localLeaves"] = r.localLeaves;
        item["authFailures"] = r.authFailures;
        item["linkFailures"] = r.linkFailures;
        item["reconnectAttempts"] = r.reconnectAttempts;
    }
}
}
