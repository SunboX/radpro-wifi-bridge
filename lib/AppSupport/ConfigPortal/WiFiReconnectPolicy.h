/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>

// Hardware-independent Wi-Fi reconnect and gateway-monitor decisions used by WiFiPortalService
// (covered by wifi_reconnect_policy_test.cpp). All timestamps are millis() values; 0 means "not set",
// and elapsed time is computed as now - start in unsigned arithmetic, which stays correct across the
// 32-bit millis() wraparound.
namespace WiFiReconnectPolicy
{
constexpr unsigned long kRetryIntervalMs = 5000;         ///< Minimum time between reconnect attempts.
constexpr unsigned long kDhcpTimeoutMs = 10000;          ///< Time allowed from association/attempt until GOT_IP.
constexpr unsigned long kGatewayProbeIntervalMs = 30000; ///< Time between gateway ping probes while connected.
constexpr uint8_t kGatewayFailureThreshold = 3;          ///< Consecutive failed probes that mark the link stale.

/** Wi-Fi mode to use for a reconnect attempt. */
enum class StationMode
{
    StationOnly,
    ApAndStation
};

/** Gateway reachability tracked across probes of one DHCP lease. */
struct GatewayHealthState
{
    bool provenReachable = false;
    uint8_t consecutiveFailures = 0;
};

/** Result of recording one gateway probe. */
enum class GatewayProbeOutcome
{
    IgnoredUntilProven, ///< Probe failed before the gateway ever answered; some gateways never reply to ping.
    Armed,              ///< First successful probe; failures are counted from now on.
    Healthy,            ///< Successful probe on an already proven gateway.
    Suspect,            ///< Failed probe below the failure threshold.
    Stale               ///< Failure threshold reached; the caller should force a reconnect.
};

/**
 * @param configPortalActive true while the WiFiManager configuration portal runs.
 * @param onboarding true while no credentials exist or the onboarding portal runs.
 * @param haveStoredCredentials true if station credentials are stored.
 * @return true if automatic reconnects must be suppressed: during onboarding, or while the configuration
 *         portal runs without stored credentials (a station attempt would disturb the captive portal).
 */
inline bool shouldSuppressRetry(bool configPortalActive, bool onboarding, bool haveStoredCredentials)
{
    return onboarding || (configPortalActive && !haveStoredCredentials);
}

/**
 * @param now Current millis() value.
 * @param lastAttemptMs millis() of the last attempt; 0 if none was made yet.
 * @param intervalMs Minimum spacing between attempts in ms.
 * @return true if no attempt was made yet or at least @p intervalMs elapsed (wraparound-safe).
 */
inline bool isRetryDue(unsigned long now, unsigned long lastAttemptMs, unsigned long intervalMs = kRetryIntervalMs)
{
    return lastAttemptMs == 0 || now - lastAttemptMs >= intervalMs;
}

/**
 * @param configPortalActive true while the configuration portal (SoftAP) runs.
 * @return ApAndStation while the portal runs so the SoftAP stays up, StationOnly otherwise.
 */
inline StationMode reconnectMode(bool configPortalActive)
{
    return configPortalActive ? StationMode::ApAndStation : StationMode::StationOnly;
}

/**
 * @param now Current millis() value.
 * @param startedAtMs millis() when association or the reconnect attempt started; 0 if none is pending.
 * @param timeoutMs Time allowed for the attempt to obtain an IP address, in ms.
 * @return true while an attempt is pending and younger than @p timeoutMs (wraparound-safe).
 */
inline bool isConnectionAttemptInFlight(unsigned long now,
                                        unsigned long startedAtMs,
                                        unsigned long timeoutMs = kDhcpTimeoutMs)
{
    return startedAtMs != 0 && now - startedAtMs < timeoutMs;
}

/**
 * Chooses the last-attempt timestamp after a station disconnect event.
 *
 * @param alreadyPending true if a reconnect was already pending (the disconnect is a failed retry).
 * @param lastAttemptMs Current last-attempt timestamp.
 * @return @p lastAttemptMs for a failed retry, so the retry interval keeps its spacing; 0 for a fresh
 *         disconnect, so the first reconnect starts immediately.
 */
inline unsigned long lastAttemptAfterDisconnect(bool alreadyPending, unsigned long lastAttemptMs)
{
    return alreadyPending ? lastAttemptMs : 0;
}

/**
 * Updates the gateway health with one probe result.
 *
 * Failures count only after the gateway answered once, so gateways that drop ICMP never trigger recovery.
 *
 * @param state Health state of the current lease; modified in place.
 * @param succeeded true if the gateway answered the probe.
 * @param failureThreshold Consecutive failures that make the link stale; the counter saturates at 255.
 * @return The resulting outcome.
 */
inline GatewayProbeOutcome recordGatewayProbe(GatewayHealthState &state,
                                              bool succeeded,
                                              uint8_t failureThreshold = kGatewayFailureThreshold)
{
    if (succeeded)
    {
        const bool wasProven = state.provenReachable;
        state.provenReachable = true;
        state.consecutiveFailures = 0;
        return wasProven ? GatewayProbeOutcome::Healthy : GatewayProbeOutcome::Armed;
    }

    if (!state.provenReachable)
    {
        return GatewayProbeOutcome::IgnoredUntilProven;
    }

    if (state.consecutiveFailures < UINT8_MAX)
    {
        ++state.consecutiveFailures;
    }

    return state.consecutiveFailures >= failureThreshold ? GatewayProbeOutcome::Stale
                                                          : GatewayProbeOutcome::Suspect;
}

/**
 * Clears the gateway health, for example after a new DHCP lease or a disconnect.
 *
 * @param state Health state to reset.
 */
inline void resetGatewayHealth(GatewayHealthState &state)
{
    state = GatewayHealthState{};
}
} // namespace WiFiReconnectPolicy
