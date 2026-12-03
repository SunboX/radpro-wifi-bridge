/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <time.h>

class DebugLogStream;

/**
 * Sets the system clock to UTC through SNTP and reports when it is valid.
 *
 * Non-blocking; driven from the Arduino loop task.
 */
class TimeSync
{
public:
    /**
     * Creates an idle synchronizer.
     *
     * @param log Log sink. Not owned, must outlive the object.
     */
    explicit TimeSync(DebugLogStream &log);

    /**
     * Advances synchronization by one step.
     *
     * Marks the clock synced once it reads 2024-01-01 or later. While Wi-Fi is
     * connected and the clock is not valid, starts SNTP once and re-requests
     * it every 10000 ms while SNTP reports no sync. Sets the process time zone
     * to UTC when SNTP starts. Never blocks.
     *
     * @param wifiConnected Whether the Wi-Fi station is connected.
     */
    void loop(bool wifiConnected);

    /**
     * Reports whether a valid time was observed.
     *
     * @return true after the clock was seen at 2024-01-01 or later.
     */
    bool synced() const { return synced_; }

    /**
     * Returns when the clock was first seen valid.
     *
     * @return Unix time in seconds, or 0 before the first sync.
     */
    time_t lastSyncEpoch() const { return lastSyncEpoch_; }

    /** Forgets the sync state so the next loop() restarts SNTP. */
    void requestResync();

private:
    /** Configures SNTP (immediate mode, 6 h interval, three public servers) and starts it. */
    void startSntp();

    /**
     * Checks the system clock.
     *
     * @return true when the clock reads 2024-01-01 or later.
     */
    bool hasValidRtc() const;

    /**
     * Records a valid clock and logs it.
     *
     * @param now Current Unix time in seconds.
     */
    void markSynced(time_t now);

    DebugLogStream &log_;
    bool sntpStarted_ = false;
    bool synced_ = false;
    bool waitLogged_ = false;
    unsigned long lastKickMs_ = 0;
    time_t lastSyncEpoch_ = 0;
};
