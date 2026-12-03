// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <sys/time.h>
#include "esp_timer.h"
#include "Logging/DebugLogStream.h"

namespace
{
/** Wall clock returned by the gettimeofday() replacement. */
timeval wallTime{};
/** Return value of the gettimeofday() replacement; -1 simulates a clock failure. */
int clockResult = 0;
/** Expected prefix for a line logged at 2024-01-01 12:34:56.123 UTC. */
constexpr const char *kUtcPrefix = "[12:34:56.123 UTC] ";

/**
 * Sets the fake wall clock and makes gettimeofday() succeed again.
 * @param seconds Seconds since the Unix epoch; 0 means "not synchronized yet".
 * @param microseconds Sub-second part, 0-999999.
 */
void setClock(time_t seconds, long microseconds)
{
    wallTime.tv_sec = seconds;
    wallTime.tv_usec = microseconds;
    clockResult = 0;
}

/** A line written in several fragments gets one timestamp, taken at its first fragment, on the serial output and in the ring buffer. */
void testFragmentedWritesShareOneTimestampOnBothOutputs()
{
    // 2024-01-01 12:34:56.123 UTC.
    setClock(1704112496, 123456);
    HardwareSerial serial;
    DebugLogStream log(serial);
    assert(log.print("Tube ") == 5);
    setClock(1704112497, 987654);
    assert(log.print("Rate: ") == 6);
    assert(log.println("27") == 3);
    assert(serial.output == std::string(kUtcPrefix) + "Tube Rate: 27\n");
    std::vector<DebugLogEntry> entries;
    log.copyEntries(entries);
    assert(entries.size() == 1);
    assert(entries[0].text == String(std::string(kUtcPrefix) + "Tube Rate: 27"));
}

/** One write with several lines, CRLF endings, and an empty line timestamps each line separately and stores the lines without line endings. */
void testMultilineAndCrLfWrites()
{
    setClock(1704112496, 123456);
    HardwareSerial serial;
    DebugLogStream log(serial);
    const std::string message = "First\r\n\nThird\n";
    assert(log.write(reinterpret_cast<const uint8_t *>(message.data()), message.size()) == message.size());
    assert(serial.output == std::string(kUtcPrefix) + "First\r\n" + kUtcPrefix + "\n" + kUtcPrefix + "Third\n");
    std::vector<DebugLogEntry> entries;
    log.copyEntries(entries);
    assert(entries.size() == 3);
    assert(entries[0].text == String(std::string(kUtcPrefix) + "First"));
    assert(entries[1].text == String(kUtcPrefix));
    assert(entries[2].text == String(std::string(kUtcPrefix) + "Third"));
}

/** Before the wall clock is set (time 0), lines carry the 64-bit uptime, beyond the 32-bit millis() rollover; afterwards they carry UTC. */
void testUptimeBeforeSyncAndUtcAfterSync()
{
    setClock(0, 0);
    // Longer than millis()'s 32-bit rollover, without losing elapsed days.
    g_test_uptime_us = 4294967296LL * 1000 + 123000;
    HardwareSerial serial;
    DebugLogStream log(serial);
    log.println("Starting");
    setClock(1704112496, 123456);
    log.println("Synced");
    assert(serial.output == std::string("[up 1193:02:47.419] Starting\n") + kUtcPrefix + "Synced\n");
    std::vector<DebugLogEntry> entries;
    log.copyEntries(entries);
    assert(entries.size() == 2);
    assert(entries[0].text == "[up 1193:02:47.419] Starting");
    assert(entries[1].text == String(std::string(kUtcPrefix) + "Synced"));
}

/** When gettimeofday() fails, lines fall back to the uptime prefix. */
void testClockFailureUsesUptime()
{
    setClock(1704112496, 123456);
    clockResult = -1;
    g_test_uptime_us = 5123000;
    HardwareSerial serial;
    DebugLogStream log(serial);
    log.println("No clock");
    assert(serial.output == "[up 00:00:05.123] No clock\n");
}

/** A line longer than one entry is split into entries of at most 320 characters that keep its original timestamp, and the next line gets a new one. */
void testLongLinesAndPartialLinesKeepTheirOriginalTimestamp()
{
    setClock(1704112496, 123456);
    HardwareSerial serial;
    DebugLogStream log(serial);
    const std::string payload(700, 'x');
    assert(log.print(payload.c_str()) == payload.size());
    std::vector<DebugLogEntry> entries;
    log.copyEntries(entries);
    assert(entries.size() == 3);
    std::string rebuilt;
    for (const auto &entry : entries)
    {
        const std::string text(entry.text.c_str());
        assert(text.find(kUtcPrefix) == 0);
        assert(text.size() <= 320);
        rebuilt += text.substr(std::strlen(kUtcPrefix));
    }
    assert(rebuilt == payload);
    assert(serial.output == std::string(kUtcPrefix) + payload);
    setClock(1704112497, 0);
    log.println();
    log.println("Next");
    log.copyEntries(entries);
    assert(entries.size() == 4);
    assert(entries.back().text == "[12:34:57.000 UTC] Next");
}

/** An empty write produces no output, and the ring buffer keeps only the newest entries up to its capacity with increasing IDs. */
void testEmptyWritesAndRingBufferBound()
{
    setClock(1704112496, 123456);
    HardwareSerial serial;
    DebugLogStream log(serial, 2);
    assert(log.write(nullptr, 0) == 0);
    assert(serial.output.empty());
    log.println("First");
    log.println("Second");
    log.println("Third");
    std::vector<DebugLogEntry> entries;
    log.copyEntries(entries);
    assert(entries.size() == 2);
    assert(entries.front().id == 2 && entries.back().id == 3);
    assert(log.latestId() == 3);
}
} // namespace

/**
 * Replaces gettimeofday() for the code under test; run_host_tests.py compiles this test with
 * -Dgettimeofday=radpro_test_gettimeofday.
 * @param now Receives the fake wall clock; must not be null.
 * @return The value of clockResult: 0 on success, -1 to simulate a failure.
 */
extern "C" int radpro_test_gettimeofday(timeval *now, void *)
{
    *now = wallTime;
    return clockResult;
}

/**
 * Runs the debug log stream tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testFragmentedWritesShareOneTimestampOnBothOutputs();
    testMultilineAndCrLfWrites();
    testUptimeBeforeSyncAndUtcAfterSync();
    testClockFailureUsesUptime();
    testLongLinesAndPartialLinesKeepTheirOriginalTimestamp();
    testEmptyWritesAndRingBufferBound();
    std::cout << "debug log stream tests passed\n";
}
