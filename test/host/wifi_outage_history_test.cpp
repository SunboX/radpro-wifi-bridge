// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "Network/WiFiOutageHistory.h"

#include <cassert>
#include <cstdint>
#include <iostream>
#include <string>
#include <type_traits>

using namespace WiFiOutage;

namespace
{
constexpr uint8_t kBeaconTimeout = 200; // WIFI_REASON_BEACON_TIMEOUT
constexpr uint8_t kNoApFound = 201;     // WIFI_REASON_NO_AP_FOUND
constexpr uint8_t kAssocLeave = 8;      // WIFI_REASON_ASSOC_LEAVE, the bridge's own disconnect while associated
constexpr uint8_t kStaLeaving = 36;     // WIFI_REASON_STA_LEAVING, the same while not associated
constexpr uint8_t kAuthFail = 202;      // WIFI_REASON_AUTH_FAIL

/**
 * Simulates one failed reconnect cycle: the attempt, the bridge's own disconnect before it,
 * and the failed association that follows.
 *
 * @param tracker Tracker to feed; modified in place.
 * @param uptimeMs millis() of the attempt; the events follow 10 ms and 3000 ms later.
 * @param failure Reason of the failed association.
 */
void failedReconnect(Tracker &tracker, uint32_t uptimeMs, uint8_t failure)
{
    tracker.reconnectAttempted(uptimeMs);
    assert(!tracker.disconnected(1, 0, uptimeMs + 10, kStaLeaving));
    assert(!tracker.disconnected(1, 0, uptimeMs + 3000, failure));
}

/** NVS stores History byte-for-byte, so it must stay a fixed-size trivially copyable record. */
void testHistoryIsAFixedSizeRecord()
{
    static_assert(std::is_trivially_copyable<History>::value, "NVS stores a fixed-size record");
    History empty;
    assert(empty.valid());
    assert(empty.count == 0);
}

/**
 * An outage opens on the first disconnect only, counts disconnects by class and the reconnect attempts,
 * keeps the starting reason, and reports the last failure reason rather than the bridge's own leaves.
 */
void testOutageCountsReconnectLoop()
{
    Tracker tracker;
    assert(tracker.disconnected(1, 1796500000, 1000, kBeaconTimeout));
    assert(tracker.open());
    for (uint32_t i = 0; i < 10; ++i)
    {
        failedReconnect(tracker, 2000 + i * 5000, kNoApFound);
    }
    assert(tracker.history.count == 1);
    const Record &record = tracker.history.at(0);
    assert(record.outcome == Outcome::Ongoing);
    assert(record.startedUtc == 1796500000);
    assert(record.firstReason == kBeaconTimeout);
    assert(record.lastReason == kNoApFound);
    assert(record.lastFailureReason == kNoApFound);
    assert(record.disconnects == 21);
    assert(record.localLeaves == 10);
    assert(record.linkFailures == 11);
    assert(record.authFailures == 0);
    assert(record.reconnectAttempts == 10);
}

/** An own disconnect after a real failure keeps the real failure as lastFailureReason. */
void testOwnLeaveDoesNotHideFailureReason()
{
    Tracker tracker;
    tracker.disconnected(1, 0, 1000, kAuthFail);
    tracker.disconnected(1, 0, 2000, kAssocLeave);
    const Record &record = tracker.history.at(0);
    assert(record.lastReason == kAssocLeave);
    assert(record.lastFailureReason == kAuthFail);
    assert(record.authFailures == 1);
}

/** Getting an IP address closes the outage with its duration, also across the millis() wraparound. */
void testRecoveryClosesOutageAcrossWraparound()
{
    Tracker tracker;
    const uint32_t start = UINT32_MAX - 999;
    tracker.disconnected(1, 0, start, kBeaconTimeout);
    Record closed{};
    assert(tracker.recovered(start + 5000, closed));
    assert(!tracker.open());
    assert(closed.outcome == Outcome::Recovered);
    assert(closed.durationMs == 5000);
    assert(tracker.history.at(0).durationMs == 5000);

    Record untouched{};
    untouched.disconnects = 7;
    assert(!tracker.recovered(start + 6000, untouched));
    assert(untouched.disconnects == 7);
}

/** Reconnect requests while connected (gateway monitor) open nothing; the next disconnect opens a new outage. */
void testAttemptsWithoutOutageAreIgnored()
{
    Tracker tracker;
    tracker.reconnectAttempted(1000);
    assert(tracker.history.count == 0);
    tracker.disconnected(1, 0, 2000, kAssocLeave);
    Record closed{};
    tracker.recovered(3000, closed);
    assert(tracker.disconnected(1, 0, 4000, kBeaconTimeout));
    assert(tracker.history.count == 2);
    assert(tracker.history.at(1).firstReason == kBeaconTimeout);
}

/**
 * A power cycle during an outage leaves it Ongoing in flash. The next boot closes it as Interrupted with
 * the time until its last event, keeps the counters, and starts a fresh outage for new disconnects.
 */
void testRestartDuringOutageIsInterrupted()
{
    Tracker before;
    before.disconnected(1, 0, 1000, kBeaconTimeout);
    failedReconnect(before, 6000, kNoApFound);
    const History saved = before.history;

    Tracker after;
    assert(after.restore(saved));
    assert(!after.open());
    const Record &record = after.history.at(0);
    assert(record.outcome == Outcome::Interrupted);
    assert(record.durationMs == 8000);
    assert(record.reconnectAttempts == 1);
    assert(record.bootId == 1);

    // Restoring an already closed history changes nothing.
    Tracker again;
    assert(!again.restore(after.history));

    assert(after.disconnected(2, 0, 500, kNoApFound));
    assert(after.history.count == 2);
    assert(after.history.at(1).bootId == 2);
}

/** A corrupt or foreign flash record is ignored instead of being adopted. */
void testInvalidHistoryIsIgnored()
{
    History corrupt;
    corrupt.version = 99;
    corrupt.count = 1;
    Tracker tracker;
    assert(!tracker.restore(corrupt));
    assert(tracker.history.count == 0);

    History badIndex;
    badIndex.next = History::capacity;
    assert(!badIndex.valid());
}

/** The ring keeps the newest History::capacity outages in chronological order. */
void testRingKeepsNewestOutages()
{
    Tracker tracker;
    Record closed{};
    for (uint8_t i = 0; i < History::capacity + 2; ++i)
    {
        tracker.disconnected(1, 0, 1000u * (i + 1), static_cast<uint8_t>(100 + i));
        tracker.recovered(1000u * (i + 1) + 500, closed);
    }
    assert(tracker.history.count == History::capacity);
    for (uint8_t i = 0; i < History::capacity; ++i)
    {
        assert(tracker.history.at(i).firstReason == 102 + i);
    }
}

/** Counters of a very long outage saturate instead of wrapping to small values. */
void testCountersSaturate()
{
    Tracker tracker;
    for (uint32_t i = 0; i < 70000; ++i)
    {
        tracker.disconnected(1, 0, i, kNoApFound);
        tracker.reconnectAttempted(i);
    }
    const Record &record = tracker.history.at(0);
    assert(record.disconnects == UINT16_MAX);
    assert(record.linkFailures == UINT16_MAX);
    assert(record.reconnectAttempts == UINT16_MAX);
}

/**
 * A single disconnect followed by a long silence and a power cycle: periodic offline observations make the
 * interrupted outage report its real length, with the lone disconnect and no reconnect attempts.
 */
void testOfflineObservationExtendsInterruptedOutage()
{
    constexpr uint8_t kAuthExpire = 2; // WIFI_REASON_AUTH_EXPIRE
    Tracker before;
    assert(before.disconnected(1, 0, 1000, kAuthExpire));
    for (uint32_t uptimeMs = 301000; uptimeMs <= 3301000; uptimeMs += 300000)
    {
        assert(!before.observedOffline(uptimeMs));
    }

    Tracker after;
    assert(after.restore(before.history));
    const Record &record = after.history.at(0);
    assert(record.outcome == Outcome::Interrupted);
    assert(record.durationMs == 3300000);
    assert(record.disconnects == 1);
    assert(record.reconnectAttempts == 0);
    assert(record.firstReason == kAuthExpire);
}

/** Offline observations change nothing while no outage is open or after it recovered. */
void testOfflineObservationWithoutOutageIsIgnored()
{
    Tracker tracker;
    tracker.observedOffline(5000);
    assert(tracker.history.count == 0);

    tracker.disconnected(1, 0, 1000, kBeaconTimeout);
    Record closed{};
    tracker.recovered(2000, closed);
    tracker.observedOffline(9000);
    assert(tracker.history.at(0).lastEventUptimeMs == 2000);
    assert(tracker.history.at(0).durationMs == 1000);
}

/** The log summary lists duration, counters and reasons on one line and never overruns its buffer. */
void testSummaryFormat()
{
    Record record{};
    record.durationMs = 133281;
    record.disconnects = 14;
    record.localLeaves = 1;
    record.authFailures = 6;
    record.linkFailures = 7;
    record.reconnectAttempts = 13;
    record.firstReason = 8;
    record.lastFailureReason = 39;
    char buffer[kSummaryBufferSize];
    const size_t length = formatSummary(record, buffer, sizeof(buffer));
    const std::string expected =
        "after 133 s: disconnects=14 (own=1 auth=6 link=7) reconnectAttempts=13 firstReason=8 lastFailureReason=39";
    assert(std::string(buffer) == expected);
    assert(length == expected.size());

    // The longest possible text still fits the documented buffer size.
    Record largest{};
    largest.durationMs = UINT32_MAX;
    largest.disconnects = largest.localLeaves = largest.authFailures = UINT16_MAX;
    largest.linkFailures = largest.reconnectAttempts = UINT16_MAX;
    largest.firstReason = largest.lastFailureReason = UINT8_MAX;
    assert(formatSummary(largest, buffer, sizeof(buffer)) < sizeof(buffer));

    // A short buffer is truncated and stays NUL-terminated.
    char small[16];
    assert(formatSummary(record, small, sizeof(small)) == expected.size());
    assert(std::string(small) == expected.substr(0, sizeof(small) - 1));
}

/** Every outcome has a stable JSON name; out-of-range values from corrupt flash are reported as unknown. */
void testOutcomeNames()
{
    assert(std::string(outcomeName(Outcome::Ongoing)) == "ongoing");
    assert(std::string(outcomeName(Outcome::Recovered)) == "recovered");
    assert(std::string(outcomeName(Outcome::Interrupted)) == "interrupted by restart");
    assert(std::string(outcomeName(static_cast<Outcome>(9))) == "unknown");
}
} // namespace

/**
 * Runs the Wi-Fi outage history tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testHistoryIsAFixedSizeRecord();
    testOutageCountsReconnectLoop();
    testOwnLeaveDoesNotHideFailureReason();
    testRecoveryClosesOutageAcrossWraparound();
    testAttemptsWithoutOutageAreIgnored();
    testRestartDuringOutageIsInterrupted();
    testInvalidHistoryIsIgnored();
    testRingKeepsNewestOutages();
    testCountersSaturate();
    testOfflineObservationExtendsInterruptedOutage();
    testOfflineObservationWithoutOutageIsIgnored();
    testSummaryFormat();
    testOutcomeNames();
    std::cout << "wifi outage history tests passed\n";
    return 0;
}
