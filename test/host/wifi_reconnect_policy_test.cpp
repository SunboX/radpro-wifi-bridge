// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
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
    std::cout << "wifi reconnect policy tests passed\n";
    return 0;
}
