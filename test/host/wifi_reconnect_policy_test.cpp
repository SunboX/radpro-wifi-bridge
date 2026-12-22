// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <cstdint>
#include <initializer_list>
#include <iostream>

#include "ConfigPortal/WiFiReconnectPolicy.h"

namespace
{
/** Station reconnect retries continue while the config portal is open if credentials are stored. */
void testStoredCredentialsKeepRetryActiveDuringConfigPortal()
{
    assert(!WiFiReconnectPolicy::shouldSuppressRetry(true, false, true));
}

/** Station reconnect retries are suppressed during first-time onboarding. */
void testOnboardingSuppressesRetry()
{
    assert(WiFiReconnectPolicy::shouldSuppressRetry(true, true, false));
}

/** A retry is due immediately without a previous attempt, and otherwise 5 s after the last one. */
void testRetryInterval()
{
    assert(WiFiReconnectPolicy::isRetryDue(1000, 0));
    assert(!WiFiReconnectPolicy::isRetryDue(5999, 1000));
    assert(WiFiReconnectPolicy::isRetryDue(6000, 1000));
}

/** Reconnecting while the portal is open uses AP+STA mode so the portal stays reachable. */
void testPortalReconnectKeepsApOnline()
{
    assert(WiFiReconnectPolicy::reconnectMode(true) == WiFiReconnectPolicy::StationMode::ApAndStation);
    assert(WiFiReconnectPolicy::reconnectMode(false) == WiFiReconnectPolicy::StationMode::StationOnly);
}

/** A connection attempt counts as in flight for the 10 s DHCP timeout, and never without a start time. */
void testConnectionAttemptWaitsForDhcp()
{
    assert(WiFiReconnectPolicy::isConnectionAttemptInFlight(10999, 1000));
    assert(!WiFiReconnectPolicy::isConnectionAttemptInFlight(11000, 1000));
    assert(!WiFiReconnectPolicy::isConnectionAttemptInFlight(1000, 0));
}

/** A repeated disconnect keeps the pending attempt time, while a first disconnect makes the retry due at once. */
void testRepeatedDisconnectPreservesRetryDelay()
{
    assert(WiFiReconnectPolicy::lastAttemptAfterDisconnect(false, 4321) == 0);
    assert(WiFiReconnectPolicy::lastAttemptAfterDisconnect(true, 4321) == 4321);
}

/** Gateway probe failures are ignored until the gateway has answered at least once. */
void testUnprovenGatewayFailuresNeverForceRecovery()
{
    WiFiReconnectPolicy::GatewayHealthState state;
    for (int i = 0; i < 10; ++i)
    {
        assert(WiFiReconnectPolicy::recordGatewayProbe(state, false) ==
               WiFiReconnectPolicy::GatewayProbeOutcome::IgnoredUntilProven);
    }
    assert(!state.provenReachable);
    assert(state.consecutiveFailures == 0);
}

/** After the gateway was proven reachable, two failures are suspect and the third marks it stale. */
void testGatewayBecomesStaleAfterThreeProvenFailures()
{
    WiFiReconnectPolicy::GatewayHealthState state;
    assert(WiFiReconnectPolicy::recordGatewayProbe(state, true) ==
           WiFiReconnectPolicy::GatewayProbeOutcome::Armed);
    assert(state.provenReachable);
    assert(WiFiReconnectPolicy::recordGatewayProbe(state, false) ==
           WiFiReconnectPolicy::GatewayProbeOutcome::Suspect);
    assert(WiFiReconnectPolicy::recordGatewayProbe(state, false) ==
           WiFiReconnectPolicy::GatewayProbeOutcome::Suspect);
    assert(WiFiReconnectPolicy::recordGatewayProbe(state, false) ==
           WiFiReconnectPolicy::GatewayProbeOutcome::Stale);
}

/** A successful gateway probe resets the failure streak and reports Healthy. */
void testGatewaySuccessClearsFailureStreak()
{
    WiFiReconnectPolicy::GatewayHealthState state;
    WiFiReconnectPolicy::recordGatewayProbe(state, true);
    WiFiReconnectPolicy::recordGatewayProbe(state, false);
    assert(WiFiReconnectPolicy::recordGatewayProbe(state, true) ==
           WiFiReconnectPolicy::GatewayProbeOutcome::Healthy);
    assert(state.consecutiveFailures == 0);
}

/** resetGatewayHealth() (on a new DHCP lease) clears the reachability proof and the failure streak. */
void testNewLeaseResetsGatewayProof()
{
    WiFiReconnectPolicy::GatewayHealthState state;
    WiFiReconnectPolicy::recordGatewayProbe(state, true);
    WiFiReconnectPolicy::recordGatewayProbe(state, false);
    WiFiReconnectPolicy::resetGatewayHealth(state);
    assert(!state.provenReachable);
    assert(state.consecutiveFailures == 0);
}

/**
 * The bridge's own disconnect, emitted by every reconnect attempt, is a local leave: WIFI_REASON_ASSOC_LEAVE from
 * an associated station, WIFI_REASON_STA_LEAVING from one that is not associated. It is not a rejected login, so a reconnect loop against a missing AP cannot raise the authentication fault.
 */
void testOwnDisconnectIsNotAnAuthenticationFailure()
{
    using WiFiReconnectPolicy::DisconnectClass;
    assert(WiFiReconnectPolicy::classifyDisconnect(8) == DisconnectClass::LocalLeave);
    assert(WiFiReconnectPolicy::classifyDisconnect(36) == DisconnectClass::LocalLeave);
}

/** Rejected logins and failed key handshakes are authentication failures. */
void testCredentialFailuresAreAuthenticationFailures()
{
    using WiFiReconnectPolicy::DisconnectClass;
    for (const uint8_t reason : {2, 15, 23, 202, 204, 205})
    {
        assert(WiFiReconnectPolicy::classifyDisconnect(reason) == DisconnectClass::Authentication);
    }
}

/** Lost beacons, a missing AP, refused or expired associations, and unknown reasons are link faults. */
void testOtherReasonsAreLinkFailures()
{
    using WiFiReconnectPolicy::DisconnectClass;
    for (const uint8_t reason : {0, 1, 3, 4, 7, 35, 37, 200, 201, 203, 255})
    {
        assert(WiFiReconnectPolicy::classifyDisconnect(reason) == DisconnectClass::Link);
    }
}

/** The station counts as online only when the driver reports an association and an IPv4 address. */
void testStationOnlineNeedsAssociationAndAddress()
{
    assert(WiFiReconnectPolicy::isStationOnline(true, true));
    assert(!WiFiReconnectPolicy::isStationOnline(true, false));  // associated, DHCP not finished or lease lost
    assert(!WiFiReconnectPolicy::isStationOnline(false, true));  // static address kept while disconnected
    assert(!WiFiReconnectPolicy::isStationOnline(false, false));
}

/**
 * After an access point deauthenticates an established connection, the driver reports the station
 * offline. The pending reconnect must then start an attempt and must not be treated as complete, even
 * though the Arduino status may still read WL_CONNECTED; the policy takes no such status.
 */
void testPendingReconnectRetriesWhileDriverReportsOffline()
{
    using WiFiReconnectPolicy::PendingReconnectStep;
    const bool attemptInFlight = false; // a fresh disconnect clears the attempt start time
    const bool stationOnline = false;
    assert(WiFiReconnectPolicy::pendingReconnectStep(attemptInFlight, stationOnline, true) ==
           PendingReconnectStep::Retry);
    assert(WiFiReconnectPolicy::pendingReconnectStep(attemptInFlight, stationOnline, false) ==
           PendingReconnectStep::Hold);
}

/** An attempt in flight is left alone, and a pending reconnect completes only once the station is online. */
void testPendingReconnectWaitsAndCompletes()
{
    using WiFiReconnectPolicy::PendingReconnectStep;
    assert(WiFiReconnectPolicy::pendingReconnectStep(true, false, true) == PendingReconnectStep::Wait);
    assert(WiFiReconnectPolicy::pendingReconnectStep(true, true, true) == PendingReconnectStep::Wait);
    assert(WiFiReconnectPolicy::pendingReconnectStep(false, true, true) == PendingReconnectStep::Complete);
    assert(WiFiReconnectPolicy::pendingReconnectStep(false, true, false) == PendingReconnectStep::Complete);
}

/**
 * An offline station always gets a reconnect scheduled unless an attempt is in flight or retries are
 * suppressed for onboarding, so it cannot rest offline with nothing pending.
 */
void testOfflineStationAlwaysGetsReconnectScheduled()
{
    assert(WiFiReconnectPolicy::shouldScheduleReconnect(false, false, false));
    assert(!WiFiReconnectPolicy::shouldScheduleReconnect(true, false, false));
    assert(!WiFiReconnectPolicy::shouldScheduleReconnect(false, true, false));
    assert(!WiFiReconnectPolicy::shouldScheduleReconnect(false, false, true));
}
} // namespace

/**
 * Runs the Wi-Fi reconnect policy tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testStoredCredentialsKeepRetryActiveDuringConfigPortal();
    testOnboardingSuppressesRetry();
    testRetryInterval();
    testPortalReconnectKeepsApOnline();
    testConnectionAttemptWaitsForDhcp();
    testRepeatedDisconnectPreservesRetryDelay();
    testUnprovenGatewayFailuresNeverForceRecovery();
    testGatewayBecomesStaleAfterThreeProvenFailures();
    testGatewaySuccessClearsFailureStreak();
    testNewLeaseResetsGatewayProof();
    testOwnDisconnectIsNotAnAuthenticationFailure();
    testCredentialFailuresAreAuthenticationFailures();
    testOtherReasonsAreLinkFailures();
    testStationOnlineNeedsAssociationAndAddress();
    testPendingReconnectRetriesWhileDriverReportsOffline();
    testPendingReconnectWaitsAndCompletes();
    testOfflineStationAlwaysGetsReconnectScheduled();
    std::cout << "wifi reconnect policy tests passed\n";
    return 0;
}
