// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Time/TimeSync.h"

#include <esp_sntp.h>

#include "Logging/DebugLogStream.h"
#include "Time/TimeSyncPolicy.h"

TimeSync::TimeSync(DebugLogStream &log)
    : log_(log)
{
}

void TimeSync::startSntp()
{
    sntp_set_sync_mode(SNTP_SYNC_MODE_IMMED);
    sntp_set_sync_interval(6UL * 60UL * 60UL * 1000UL);
    // Arduino-ESP32 3.3.12 configTime(0, 0, ...) also sets TZ to "UTC0DST0", which is UTC. Nothing else
    // may set TZ: newlib's setenv() keeps the old string when the new value is longer, so switching
    // between "UTC" and "UTC0DST0" on every retry lost about 20 bytes of heap each time.
    configTime(0, 0, "pool.ntp.org", "time.nist.gov", "time.google.com");
    sntpStarted_ = true;
    lastRequestMs_ = millis();
}

void TimeSync::restartSntp()
{
    // ESP-IDF 5.5.5 sntp_restart() stops and starts the running client in the tcpip task, as
    // configTime() does, but leaves the servers and TZ alone. It returns false if the client is stopped.
    if (!esp_sntp_restart())
    {
        startSntp();
        return;
    }
    lastRequestMs_ = millis();
}

void TimeSync::logTime(const char *label, time_t now)
{
    struct tm tmInfo;
    gmtime_r(&now, &tmInfo);
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tmInfo);
    log_.print(label);
    log_.println(buf);
}

void TimeSync::loop(bool wifiConnected)
{
    // The status reads "completed" once per answer, so it is only queried until the first one.
    if (sntpStarted_ && !ntpAnswered_ && sntp_get_sync_status() == SNTP_SYNC_STATUS_COMPLETED)
    {
        ntpAnswered_ = true;
        logTime("Time synchronized: ", time(nullptr));
    }

    const time_t now = time(nullptr);
    if (!clockUsable_ && TimeSyncPolicy::isClockUsable(now))
    {
        clockUsable_ = true;
        if (!ntpAnswered_)
        {
            logTime("Clock kept across the restart, not yet confirmed by NTP: ", now);
        }
    }

    switch (TimeSyncPolicy::nextNtpAction(wifiConnected, sntpStarted_, ntpAnswered_, clockUsable_, millis() - lastRequestMs_))
    {
    case TimeSyncPolicy::NtpAction::Start:
        startSntp();
        log_.println(F("NTP sync requested (pool.ntp.org/time.nist.gov/time.google.com)."));
        break;
    case TimeSyncPolicy::NtpAction::Restart:
        restartSntp();
        log_.println(F("NTP sync retry…"));
        break;
    case TimeSyncPolicy::NtpAction::None:
        break;
    }
}
