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

// ESP-IDF 5.5.5 `wifi_err_reason_t` values (esp_wifi_types_generic.h) used by classifyDisconnect(). Mirrored here so
// the policy stays host-compilable; WiFiPortalServiceConnection.cpp static_asserts them against the real enum.
constexpr uint8_t kReasonAuthExpire = 2;            ///< WIFI_REASON_AUTH_EXPIRE
constexpr uint8_t kReasonAssocLeave = 8;            ///< WIFI_REASON_ASSOC_LEAVE
constexpr uint8_t kReason4WayHandshakeTimeout = 15; ///< WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT
constexpr uint8_t kReason8021xAuthFailed = 23;      ///< WIFI_REASON_802_1X_AUTH_FAILED
constexpr uint8_t kReasonStaLeaving = 36;           ///< WIFI_REASON_STA_LEAVING
constexpr uint8_t kReasonAuthFail = 202;            ///< WIFI_REASON_AUTH_FAIL
constexpr uint8_t kReasonHandshakeTimeout = 204;    ///< WIFI_REASON_HANDSHAKE_TIMEOUT
constexpr uint8_t kReasonConnectionFail = 205;      ///< WIFI_REASON_CONNECTION_FAIL

/** What a station disconnect event says about the link. */
enum class DisconnectClass : uint8_t
{
    LocalLeave,     ///< The bridge left the AP itself with esp_wifi_disconnect().
    Authentication, ///< The AP rejected authentication or the key handshake failed.
    Link            ///< Lost beacons, AP not found, association refused, or any other link fault.
};

/**
 * Classifies a station disconnect reason.
 *
 * ESP-IDF reports WIFI_REASON_ASSOC_LEAVE when the station itself calls esp_wifi_disconnect() (ESP-IDF
 * Wi-Fi guide, "Wi-Fi Reason Code"). WiFiPortalService::attemptReconnect() calls
 * esp_wifi_disconnect() before esp_wifi_connect(), so a reconnect attempt can emit this reason. It is not
 * evidence of a rejected login and must not raise the authentication fault. While the station is not
 * associated, the same call reports WIFI_REASON_STA_LEAVING instead (seen on ESP-IDF 5.5.5 with the AP
 * switched off, once per attempt); IEEE 802.11 defines that code as the station leaving, too. Counting it
 * as a link fault would hide the reason of the real failure. Inactivity timeouts
 * (WIFI_REASON_ASSOC_EXPIRE) are link faults for the same reason.
 *
 * @param reason ESP-IDF `wifi_err_reason_t` value from the disconnect event (0-255).
 * @return LocalLeave for the bridge's own disconnects, Authentication for credential and key-handshake
 *         failures, Link for everything else.
 */
inline DisconnectClass classifyDisconnect(uint8_t reason)
{
    switch (reason)
    {
    case kReasonAssocLeave:
    case kReasonStaLeaving:
        return DisconnectClass::LocalLeave;
    case kReasonAuthExpire:
    case kReason4WayHandshakeTimeout:
    case kReason8021xAuthFailed:
    case kReasonAuthFail:
    case kReasonHandshakeTimeout:
    case kReasonConnectionFail:
        return DisconnectClass::Authentication;
    default:
        return DisconnectClass::Link;
    }
}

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
 * Decides whether the station is online from the Wi-Fi driver's own state.
 *
 * The reconnect state machine must not use Arduino `WiFi.status()` for this. Arduino-ESP32 3.3.12
 * `STAClass::_onStaArduinoEvent()` leaves the status unchanged for WIFI_REASON_AUTH_EXPIRE. When an
 * access point deauthenticates an established connection with that reason, the status stays WL_CONNECTED
 * until IP_EVENT_STA_LOST_IP arrives 120 s later (CONFIG_ESP_NETIF_IP_LOST_TIMER_INTERVAL). A state machine
 * that trusts it treats its pending reconnect as complete and never calls esp_wifi_connect() again.
 *
 * @param associated true if esp_wifi_sta_get_ap_info() reports an associated access point.
 * @param hasIpv4Address true if the station interface has a non-zero IPv4 address.
 * @return true only when the station is associated and has an address.
 */
inline bool isStationOnline(bool associated, bool hasIpv4Address)
{
    return associated && hasIpv4Address;
}

/**
 * Decides whether a reconnect must be scheduled although none is pending.
 *
 * ESP-IDF never reconnects a station by itself and the bridge disables the Arduino auto-reconnect, so an
 * offline station without a pending reconnect would stay offline. This keeps that state from persisting,
 * whichever path cleared the pending flag.
 *
 * @param stationOnline Result of isStationOnline().
 * @param attemptInFlight true while a connection attempt is younger than the DHCP timeout.
 * @param retrySuppressed Result of shouldSuppressRetry().
 * @return true if the station is offline, no attempt is in flight, and retries are allowed.
 */
inline bool shouldScheduleReconnect(bool stationOnline, bool attemptInFlight, bool retrySuppressed)
{
    return !stationOnline && !attemptInFlight && !retrySuppressed;
}

/** Next step for a pending reconnect. */
enum class PendingReconnectStep : uint8_t
{
    Wait,     ///< An attempt is in flight; give association and DHCP time to finish.
    Complete, ///< The station is online; clear the pending reconnect.
    Retry,    ///< Start a reconnect attempt now.
    Hold      ///< Offline, but the retry interval has not elapsed yet.
};

/**
 * Chooses the next step for a pending reconnect.
 *
 * @param attemptInFlight true while a connection attempt is younger than the DHCP timeout.
 * @param stationOnline Result of isStationOnline(); never the Arduino `WiFi.status()`.
 * @param retryDue Result of isRetryDue().
 * @return Wait while an attempt is in flight, Complete once the station is online, otherwise Retry when
 *         the retry interval elapsed and Hold when it did not.
 */
inline PendingReconnectStep pendingReconnectStep(bool attemptInFlight, bool stationOnline, bool retryDue)
{
    if (attemptInFlight)
    {
        return PendingReconnectStep::Wait;
    }
    if (stationOnline)
    {
        return PendingReconnectStep::Complete;
    }
    return retryDue ? PendingReconnectStep::Retry : PendingReconnectStep::Hold;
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
