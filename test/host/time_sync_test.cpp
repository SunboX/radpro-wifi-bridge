// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>

#include <esp_sntp.h>

#include "Logging/DebugLogStream.h"
#include "Time/TimeSync.h"
#include "Time/TimeSyncPolicy.h"

using TimeSyncPolicy::kMinValidEpoch;
using TimeSyncPolicy::kRetryMs;

namespace
{
/** Wall clock in Unix seconds that the code under test reads through time(). */
time_t wallClock = 0;

/**
 * Counts the occurrences of a text in a log.
 * @param log Text written to the serial port.
 * @param text Text to count; must not be empty.
 * @return Number of non-overlapping occurrences.
 */
size_t count(const std::string &log, const char *text)
{
    size_t found = 0;
    for (size_t at = log.find(text); at != std::string::npos; at = log.find(text, at + std::strlen(text)))
    {
        ++found;
    }
    return found;
}

/** Puts the SNTP and clock stand-ins back to a fresh boot with an unset clock and a marker in TZ. */
void reset()
{
    wallClock = 0;
    setMillis(0);
    g_test_sntp_enabled = false;
    g_test_config_time_calls = 0;
    g_test_config_time_server = nullptr;
    g_test_sntp_restarts = 0;
    g_test_sntp_sync_interval_ms = 0;
    g_test_sntp_sync_mode = SNTP_SYNC_MODE_SMOOTH;
    g_test_sntp_sync_status = SNTP_SYNC_STATUS_RESET;
    setenv("TZ", "MARKER", 1);
}
} // namespace

/**
 * Replaces time() for the code under test; run_host_tests.py compiles this test with -Dtime=radpro_test_time.
 * @param out Receives the fake wall clock when not null.
 * @return The fake wall clock in Unix seconds.
 */
extern "C" time_t radpro_test_time(time_t *out)
{
    if (out)
    {
        *out = wallClock;
    }
    return wallClock;
}

/** Verifies that SNTP waits for Wi-Fi and is configured once when it starts. */
static void testStartsOnceWifiIsUp()
{
    reset();
    HardwareSerial serial;
    DebugLogStream log(serial);
    TimeSync sync(log);
    sync.loop(false);
    assert(g_test_config_time_calls == 0 && !sync.synced());
    sync.loop(true);
    assert(g_test_config_time_calls == 1);
    assert(std::strcmp(g_test_config_time_server, "pool.ntp.org") == 0);
    assert(g_test_sntp_sync_mode == SNTP_SYNC_MODE_IMMED);
    assert(g_test_sntp_sync_interval_ms == 6UL * 60UL * 60UL * 1000UL);
    assert(count(serial.output, "NTP sync requested") == 1);
}

/**
 * Verifies that retries restart the client without configuring it again or touching TZ. Changing TZ
 * between values of different length leaks on the ESP32, because newlib's setenv() keeps the old string.
 */
static void testRetriesLeaveTimeZoneAlone()
{
    reset();
    HardwareSerial serial;
    DebugLogStream log(serial);
    TimeSync sync(log);
    sync.loop(true);
    for (int retry = 1; retry <= 30; ++retry)
    {
        advanceMillis(kRetryMs - 1);
        sync.loop(true);
        assert(g_test_sntp_restarts == retry - 1);
        advanceMillis(1);
        sync.loop(true);
        assert(g_test_sntp_restarts == retry);
    }
    assert(g_test_config_time_calls == 1);
    assert(std::strcmp(getenv("TZ"), "MARKER") == 0);
    assert(count(serial.output, "NTP sync retry") == 30);
}

/** Verifies that a retry starts the client again when it is no longer running. */
static void testRetryStartsStoppedClient()
{
    reset();
    HardwareSerial serial;
    DebugLogStream log(serial);
    TimeSync sync(log);
    sync.loop(true);
    g_test_sntp_enabled = false;
    advanceMillis(kRetryMs);
    sync.loop(true);
    assert(g_test_config_time_calls == 2 && g_test_sntp_restarts == 0);
    // The fallback start also resets the retry interval.
    advanceMillis(kRetryMs - 1);
    sync.loop(true);
    assert(g_test_config_time_calls == 2 && g_test_sntp_restarts == 0);
}

/** Verifies that retries pause without Wi-Fi and stop once NTP answered. */
static void testRetriesStopAfterAnswer()
{
    reset();
    HardwareSerial serial;
    DebugLogStream log(serial);
    TimeSync sync(log);
    sync.loop(true);
    advanceMillis(5 * kRetryMs);
    sync.loop(false);
    assert(g_test_sntp_restarts == 0);
    wallClock = kMinValidEpoch + 1000;
    g_test_sntp_sync_status = SNTP_SYNC_STATUS_COMPLETED;
    sync.loop(true);
    assert(sync.synced() && g_test_sntp_restarts == 0);
    assert(count(serial.output, "Time synchronized") == 1);
    advanceMillis(100 * kRetryMs);
    sync.loop(true);
    assert(g_test_sntp_restarts == 0 && g_test_config_time_calls == 1);
}

/** Verifies that a clock kept across a software reset is usable at once and still gets one NTP start. */
static void testKeptClockStartsWithoutRetries()
{
    reset();
    HardwareSerial serial;
    DebugLogStream log(serial);
    TimeSync sync(log);
    wallClock = kMinValidEpoch + 1000;
    sync.loop(false);
    assert(sync.synced() && g_test_config_time_calls == 0);
    assert(count(serial.output, "Clock kept across the restart") == 1);
    sync.loop(true);
    advanceMillis(100 * kRetryMs);
    sync.loop(true);
    assert(g_test_config_time_calls == 1 && g_test_sntp_restarts == 0);
}

/**
 * Runs the SNTP client checks.
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    testStartsOnceWifiIsUp();
    testRetriesLeaveTimeZoneAlone();
    testRetryStartsStoppedClient();
    testRetriesStopAfterAnswer();
    testKeptClockStartsWithoutRetries();
    return 0;
}
