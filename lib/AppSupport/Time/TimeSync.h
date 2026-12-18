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
 * Sets the system clock to UTC through SNTP and reports when it is usable.
 *
 * SNTP is started once per boot, also when the RTC kept the clock across a software reset (see
 * TimeSyncPolicy.h). lwIP then repeats the query every 6 hours on its own.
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
     * Starts SNTP as soon as Wi-Fi is connected and restarts it every 10000 ms
     * while the clock is still unusable. Logs once when the clock becomes
     * usable and once when the first NTP answer arrives. The first start sets
     * the process time zone (TZ) to UTC through configTime(); restarts leave
     * TZ alone. Never blocks.
     *
     * @param wifiConnected Whether the Wi-Fi station is connected.
     */
    void loop(bool wifiConnected);

    /**
     * Reports whether the clock can be used. It may still be off by minutes
     * after a software reset until the first NTP answer arrives.
     *
     * @return true after the clock was seen at 2024-01-01 or later.
     */
    bool synced() const { return clockUsable_; }

private:
    /**
     * Configures SNTP (immediate mode, 6 h interval, three public servers, TZ set to UTC) and starts it.
     * Records the request time for the retry interval.
     */
    void startSntp();

    /**
     * Restarts the running SNTP client without configuring it again, so the retry never touches TZ.
     * Falls back to startSntp() when the client is not running. Records the request time.
     */
    void restartSntp();

    /**
     * Logs a time in UTC.
     *
     * @param label Text in front of the time; must not be null.
     * @param now Unix time in seconds.
     */
    void logTime(const char *label, time_t now);

    DebugLogStream &log_;
    bool sntpStarted_ = false;        ///< SNTP was started since boot.
    bool ntpAnswered_ = false;        ///< An NTP server answered since boot.
    bool clockUsable_ = false;        ///< The clock was seen at 2024-01-01 or later.
    unsigned long lastRequestMs_ = 0; ///< millis() of the last SNTP start; only valid when sntpStarted_ is true.
};
