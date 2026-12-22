/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "ConfigPortal/WiFiReconnectPolicy.h"
#include "Network/WiFiOutageRecorder.h"
#include "Runtime/StallRecorder.h"

#include <Arduino.h>
#include <algorithm>
#include <cstring>
#include <esp_wifi.h>

// WiFiReconnectPolicy mirrors these ESP-IDF reason codes so it stays host-testable.
static_assert(WiFiReconnectPolicy::kReasonAuthExpire == WIFI_REASON_AUTH_EXPIRE, "ESP-IDF reason code changed");
static_assert(WiFiReconnectPolicy::kReasonAssocLeave == WIFI_REASON_ASSOC_LEAVE, "ESP-IDF reason code changed");
static_assert(WiFiReconnectPolicy::kReason4WayHandshakeTimeout == WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT,
              "ESP-IDF reason code changed");
static_assert(WiFiReconnectPolicy::kReason8021xAuthFailed == WIFI_REASON_802_1X_AUTH_FAILED, "ESP-IDF reason code changed");
static_assert(WiFiReconnectPolicy::kReasonStaLeaving == WIFI_REASON_STA_LEAVING, "ESP-IDF reason code changed");
static_assert(WiFiReconnectPolicy::kReasonAuthFail == WIFI_REASON_AUTH_FAIL, "ESP-IDF reason code changed");
static_assert(WiFiReconnectPolicy::kReasonHandshakeTimeout == WIFI_REASON_HANDSHAKE_TIMEOUT, "ESP-IDF reason code changed");
static_assert(WiFiReconnectPolicy::kReasonConnectionFail == WIFI_REASON_CONNECTION_FAIL, "ESP-IDF reason code changed");

void WiFiPortalService::handleWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info)
{
    switch (event)
    {
    case ARDUINO_EVENT_WIFI_STA_GOT_IP:
    {
        IPAddress ip(info.got_ip.ip_info.ip.addr);
        IPAddress gateway(info.got_ip.ip_info.gw.addr);
        IPAddress netmask(info.got_ip.ip_info.netmask.addr);
        logConnectionDetails(ip, gateway, netmask);
        lastStatus_ = WL_CONNECTED;
        pendingReconnect_ = false;
        lastReconnectAttemptMs_ = 0;
        waitingForIpSinceMs_ = 0;
        resetGatewayMonitor(gateway);
        led_.clearFault(FaultCode::WifiDhcpFailure);
        led_.clearFault(FaultCode::WifiPortalStuck);
        led_.clearFault(FaultCode::PortalReconnectFailed);
        led_.clearFault(FaultCode::WifiAuthFailure);
        WiFiOutage::Record outage{};
        if (WiFiOutageRecorder::recovered(outage))
        {
            logOutage("Wi-Fi outage ended", outage);
        }
        break;
    }
    case ARDUINO_EVENT_WIFI_AP_START:
        log_.print(F("SoftAP started. IP="));
        log_.println(WiFi.softAPIP());
        logPortalState("event:AP_START");
        disablePortalPowerSave();
        break;
    case ARDUINO_EVENT_WIFI_AP_STOP:
        log_.println(F("SoftAP stopped."));
        logPortalState("event:AP_STOP");
        restorePortalPowerSave();
        break;
    case ARDUINO_EVENT_WIFI_AP_STACONNECTED:
    {
        char mac[18] = {0};
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                 info.wifi_ap_staconnected.mac[0], info.wifi_ap_staconnected.mac[1], info.wifi_ap_staconnected.mac[2],
                 info.wifi_ap_staconnected.mac[3], info.wifi_ap_staconnected.mac[4], info.wifi_ap_staconnected.mac[5]);
        log_.print(F("AP client connected: "));
        log_.print(mac);
        log_.print(F(" AID="));
        log_.println(info.wifi_ap_staconnected.aid);
        logPortalState("event:AP_STACONNECTED");
        break;
    }
    case ARDUINO_EVENT_WIFI_AP_STADISCONNECTED:
    {
        char mac[18] = {0};
        snprintf(mac, sizeof(mac), "%02X:%02X:%02X:%02X:%02X:%02X",
                 info.wifi_ap_stadisconnected.mac[0], info.wifi_ap_stadisconnected.mac[1], info.wifi_ap_stadisconnected.mac[2],
                 info.wifi_ap_stadisconnected.mac[3], info.wifi_ap_stadisconnected.mac[4], info.wifi_ap_stadisconnected.mac[5]);
        log_.print(F("AP client disconnected: "));
        log_.print(mac);
        log_.print(F(" AID="));
        log_.println(info.wifi_ap_stadisconnected.aid);
        logPortalState("event:AP_STADISCONNECTED");
        break;
    }
    case ARDUINO_EVENT_WIFI_STA_CONNECTED:
    {
        char ssid[33] = {0}; // 802.11 SSIDs are at most 32 bytes and not NUL-terminated in the event
        size_t len = std::min<size_t>(info.wifi_sta_connected.ssid_len, sizeof(ssid) - 1);
        memcpy(ssid, info.wifi_sta_connected.ssid, len);
        lastKnownSsid_ = String(ssid);
        String passCandidate = WiFi.psk();
        if (passCandidate.length())
        {
            lastKnownPass_ = passCandidate;
        }
        if (lastStatus_ != WL_CONNECTED)
        {
            log_.print("Wi-Fi connected to AP: ");
            log_.println(ssid);
        }
        logPortalState("event:STA_CONNECTED");
        lastStatus_ = WL_CONNECTED;
        if (waitingForIpSinceMs_ == 0)
        {
            const unsigned long now = millis();
            waitingForIpSinceMs_ = now == 0 ? 1 : now; // 0 means "not waiting for an IP address"
        }
        led_.clearFault(FaultCode::WifiAuthFailure);
        break;
    }
    case ARDUINO_EVENT_WIFI_STA_DISCONNECTED:
        StallRecorder::wifiDisconnected(info.wifi_sta_disconnected.reason);
        if (lastStatus_ != WL_DISCONNECTED)
        {
            log_.print("Wi-Fi disconnected (reason ");
            log_.print(info.wifi_sta_disconnected.reason);
            log_.println(")");
        }
        logPortalState("event:STA_DISCONNECTED");
        lastStatus_ = WL_DISCONNECTED;
        hasLoggedIp_ = false;
        lastIp_ = IPAddress();
        {
            bool portalActive = manager_.getConfigPortalActive();
            bool haveCredentials = hasStoredCredentials();
            bool onboarding = onboardingMode_ || !haveCredentials;
            if (WiFiReconnectPolicy::shouldSuppressRetry(portalActive, onboarding, haveCredentials))
            {
                log_.println(F("Ignoring STA disconnect while captive portal is active/onboarding."));
                pendingReconnect_ = false;
                lastReconnectAttemptMs_ = 0;
                waitingForIpSinceMs_ = 0;
                break;
            }
        }
        {
            const bool alreadyPending = pendingReconnect_;
            pendingReconnect_ = true;
            lastReconnectAttemptMs_ = WiFiReconnectPolicy::lastAttemptAfterDisconnect(
                alreadyPending, lastReconnectAttemptMs_);
            if (!alreadyPending)
            {
                waitingForIpSinceMs_ = 0;
            }
        }
        resetGatewayMonitor();
        WiFiOutageRecorder::disconnected(info.wifi_sta_disconnected.reason);
        // Rejected logins point at credentials or the AP; other link faults are reported as DHCP/link
        // faults. The bridge's own disconnect (every reconnect attempt emits one) raises no fault, so the
        // LED keeps showing the fault of the real attempt.
        switch (WiFiReconnectPolicy::classifyDisconnect(info.wifi_sta_disconnected.reason))
        {
        case WiFiReconnectPolicy::DisconnectClass::Authentication:
            led_.activateFault(FaultCode::WifiAuthFailure);
            break;
        case WiFiReconnectPolicy::DisconnectClass::Link:
            led_.activateFault(FaultCode::WifiDhcpFailure);
            break;
        case WiFiReconnectPolicy::DisconnectClass::LocalLeave:
            break;
        }
        break;
    default:
        break;
    }
}

void WiFiPortalService::logStatusIfNeeded()
{
    wl_status_t current = WiFi.status();
    if (current != lastStatus_)
    {
        lastStatus_ = current;
        if (current == WL_CONNECTED)
        {
            hasLoggedIp_ = false;
            if (loggingEnabled_)
            {
                logStatus();
            }
        }
        else
        {
            lastIp_ = IPAddress();
            hasLoggedIp_ = false;
            if (loggingEnabled_)
            {
                log_.println("Wi-Fi not connected.");
            }
        }
    }
    else if (current == WL_CONNECTED && !hasLoggedIp_)
    {
        IPAddress ip = WiFi.localIP();
        if (ip != IPAddress(0, 0, 0, 0))
        {
            logConnectionDetails(ip, WiFi.gatewayIP(), WiFi.subnetMask());
        }
    }
}

void WiFiPortalService::logConnectionDetails(const IPAddress &ip, const IPAddress &gateway, const IPAddress &mask)
{
    if (ip == IPAddress(0, 0, 0, 0))
    {
        return;
    }
    bool alreadyLogged = hasLoggedIp_ && (ip == lastIp_);
    lastIp_ = ip;

    if (!loggingEnabled_)
    {
        hasLoggedIp_ = false;
        return;
    }

    if (alreadyLogged)
    {
        return;
    }

    log_.print("Wi-Fi connected: ");
    log_.print(WiFi.SSID());
    log_.print(" (");
    log_.print(ip);
    log_.println(")");
    log_.print("Gateway: ");
    log_.print(gateway);
    log_.print("  Mask: ");
    log_.println(mask);
    log_.print("RSSI: ");
    log_.print(WiFi.RSSI());
    log_.println(" dBm");

    hasLoggedIp_ = true;
}

void WiFiPortalService::logStatus()
{
    if (!loggingEnabled_)
    {
        return;
    }

    wl_status_t status = WiFi.status();
    if (status == WL_CONNECTED)
    {
        logConnectionDetails(WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask());
    }
    else
    {
        log_.println("Wi-Fi not connected.");
    }
}

void WiFiPortalService::logPortalState(const char *context)
{
    log_.print(F("Portal state"));
    if (context && context[0])
    {
        log_.print(F(" ("));
        log_.print(context);
        log_.print(F(")"));
    }
    log_.print(F(": status="));
    log_.print(static_cast<int>(WiFi.status()));
    log_.print(F(" configPortalActive="));
    log_.print(manager_.getConfigPortalActive() ? F("yes") : F("no"));
    log_.print(F(" webPortalActive="));
    log_.print(manager_.getWebPortalActive() ? F("yes") : F("no"));
    log_.print(F(" routesRegistered="));
    log_.print(routesRegistered_ ? F("yes") : F("no"));

    wifi_mode_t mode = WIFI_MODE_NULL;
    if (esp_wifi_get_mode(&mode) == ESP_OK)
    {
        log_.print(F(" mode="));
        switch (mode)
        {
        case WIFI_MODE_NULL:
            log_.print(F("NULL"));
            break;
        case WIFI_MODE_STA:
            log_.print(F("STA"));
            break;
        case WIFI_MODE_AP:
            log_.print(F("AP"));
            break;
        case WIFI_MODE_APSTA:
            log_.print(F("AP+STA"));
            break;
        default:
            log_.print(static_cast<int>(mode));
            break;
        }
    }

    IPAddress staIp = WiFi.localIP();
    IPAddress apIp = WiFi.softAPIP();
    log_.print(F(" staIP="));
    log_.print(staIp);
    log_.print(F(" apIP="));
    log_.print(apIp);
    log_.print(F(" apClients="));
    log_.print(WiFi.softAPgetStationNum());

    String ssid = WiFi.SSID();
    if (ssid.length())
    {
        log_.print(F(" ssid=\""));
        log_.print(ssid);
        log_.print(F("\""));
    }
    String apSsid = WiFi.softAPSSID();
    if (apSsid.length())
    {
        log_.print(F(" apSsid=\""));
        log_.print(apSsid);
        log_.print(F("\""));
    }
    log_.println();
}

void WiFiPortalService::attemptReconnect()
{
    const unsigned long now = millis();
    lastReconnectAttemptMs_ = now == 0 ? 1 : now;
    waitingForIpSinceMs_ = lastReconnectAttemptMs_;
    log_.println("Wi-Fi reconnect pending; attempting to rejoin.");
    WiFiOutageRecorder::reconnectAttempted();

    WiFiReconnectPolicy::StationMode mode = WiFiReconnectPolicy::reconnectMode(manager_.getConfigPortalActive());
    WiFi.mode(mode == WiFiReconnectPolicy::StationMode::ApAndStation ? WIFI_AP_STA : WIFI_STA);

    // Drop the previous attempt before starting a new one. Arduino-ESP32 3.x WiFi.reconnect() disconnects
    // only an associated station. While the driver is still connecting, its esp_wifi_connect() then fails
    // with ESP_ERR_WIFI_CONN, and a stuck attempt would never be replaced.
    if (esp_wifi_disconnect() == ESP_OK && esp_wifi_connect() == ESP_OK)
    {
        log_.println("Wi-Fi reconnect requested.");
        return;
    }

    String ssid = lastKnownSsid_.length() ? lastKnownSsid_ : WiFi.SSID();
    String pass = lastKnownPass_.length() ? lastKnownPass_ : WiFi.psk();

    if (ssid.length())
    {
        if (pass.length())
        {
            log_.print("Wi-Fi.begin(");
            log_.print(ssid);
            log_.println(") with passphrase.");
            WiFi.begin(ssid.c_str(), pass.c_str());
        }
        else
        {
            log_.print("Wi-Fi.begin(");
            log_.print(ssid);
            log_.println(") without passphrase.");
            WiFi.begin(ssid.c_str());
        }
    }
    else
    {
        log_.println("Wi-Fi.begin() with stored credentials.");
        WiFi.begin();
    }
}

bool WiFiPortalService::stationOnline() const
{
    // Read the address first: it is a plain netif lookup, and an offline station then skips the driver call.
    const bool hasIpv4Address = WiFi.localIP() != IPAddress(0, 0, 0, 0);
    wifi_ap_record_t accessPoint;
    // ESP-IDF 5.5.5 esp_wifi_sta_get_ap_info() returns ESP_ERR_WIFI_NOT_CONNECT while the station is not
    // associated, independent of the status the Arduino layer derived from earlier events.
    const bool associated = hasIpv4Address && esp_wifi_sta_get_ap_info(&accessPoint) == ESP_OK;
    return WiFiReconnectPolicy::isStationOnline(associated, hasIpv4Address);
}

void WiFiPortalService::logOutage(const char *prefix, const WiFiOutage::Record &outage)
{
    char summary[WiFiOutage::kSummaryBufferSize];
    WiFiOutage::formatSummary(outage, summary, sizeof(summary));
    String line(prefix);
    line += ' ';
    line += summary;
    log_.println(line);
}

void WiFiPortalService::resetGatewayMonitor(const IPAddress &gateway)
{
    ++gatewayLeaseGeneration_;
    monitoredGateway_ = gateway;
    lastGatewayProbeMs_ = 0;
    WiFiReconnectPolicy::resetGatewayHealth(gatewayHealth_);
}

void WiFiPortalService::maintainGatewayMonitor(bool connected)
{
    bool probeFinished = false;
    bool probeSucceeded = false;
    uint32_t probeGeneration = 0;

    portENTER_CRITICAL(&gatewayProbeLock_);
    if (gatewayProbeFinished_)
    {
        probeFinished = true;
        probeSucceeded = gatewayProbeSucceeded_;
        probeGeneration = gatewayProbeResultGeneration_;
        gatewayProbeFinished_ = false;
        gatewayProbeSucceeded_ = false;
    }
    portEXIT_CRITICAL(&gatewayProbeLock_);

    if (probeFinished)
    {
        gatewayProbeInFlight_ = false;
        // Ignore results of probes started before the last GOT_IP/disconnect (resetGatewayMonitor()).
        if (connected && probeGeneration == gatewayLeaseGeneration_)
        {
            const uint8_t previousFailures = gatewayHealth_.consecutiveFailures;
            const WiFiReconnectPolicy::GatewayProbeOutcome outcome =
                WiFiReconnectPolicy::recordGatewayProbe(gatewayHealth_, probeSucceeded);

            switch (outcome)
            {
            case WiFiReconnectPolicy::GatewayProbeOutcome::Armed:
                log_.print(F("Wi-Fi gateway monitor armed after successful probe to "));
                log_.println(monitoredGateway_);
                break;
            case WiFiReconnectPolicy::GatewayProbeOutcome::Healthy:
                if (previousFailures > 0)
                {
                    log_.println(F("Wi-Fi gateway probe recovered."));
                }
                break;
            case WiFiReconnectPolicy::GatewayProbeOutcome::Suspect:
                log_.print(F("Wi-Fi gateway probe failed ("));
                log_.print(gatewayHealth_.consecutiveFailures);
                log_.print('/');
                log_.print(WiFiReconnectPolicy::kGatewayFailureThreshold);
                log_.println(F(")."));
                break;
            case WiFiReconnectPolicy::GatewayProbeOutcome::Stale:
                log_.print(F("Wi-Fi gateway unreachable after "));
                log_.print(gatewayHealth_.consecutiveFailures);
                log_.println(F(" probes; forcing stale-link recovery."));
                resetGatewayMonitor();
                pendingReconnect_ = true;
                lastReconnectAttemptMs_ = 0;
                waitingForIpSinceMs_ = 0;
                attemptReconnect();
                return;
            case WiFiReconnectPolicy::GatewayProbeOutcome::IgnoredUntilProven:
                break;
            }
        }
    }

    if (!connected || pendingReconnect_ || gatewayProbeInFlight_ ||
        monitoredGateway_ == IPAddress(0, 0, 0, 0))
    {
        return;
    }

    const unsigned long now = millis();
    if (lastGatewayProbeMs_ != 0 &&
        now - lastGatewayProbeMs_ < WiFiReconnectPolicy::kGatewayProbeIntervalMs)
    {
        return;
    }

    startGatewayProbe(monitoredGateway_, now);
}

bool WiFiPortalService::startGatewayProbe(const IPAddress &gateway, unsigned long now)
{
    lastGatewayProbeMs_ = now == 0 ? 1 : now;

    esp_ping_config_t config = ESP_PING_DEFAULT_CONFIG();
    config.count = 1;
    config.timeout_ms = 1000;
    IP4_ADDR(ip_2_ip4(&config.target_addr), gateway[0], gateway[1], gateway[2], gateway[3]);
    IP_SET_TYPE_VAL(config.target_addr, IPADDR_TYPE_V4);

    esp_ping_callbacks_t callbacks = {};
    callbacks.cb_args = this;
    callbacks.on_ping_success = &WiFiPortalService::onGatewayPingSuccess;
    callbacks.on_ping_timeout = &WiFiPortalService::onGatewayPingTimeout;
    callbacks.on_ping_end = &WiFiPortalService::onGatewayPingEnd;

    esp_ping_handle_t handle = nullptr;
    esp_err_t err = esp_ping_new_session(&config, &callbacks, &handle);
    if (err != ESP_OK)
    {
        log_.print(F("Could not create Wi-Fi gateway probe: "));
        log_.println(esp_err_to_name(err));
        return false;
    }

    portENTER_CRITICAL(&gatewayProbeLock_);
    gatewayProbeSucceeded_ = false;
    gatewayProbeFinished_ = false;
    portEXIT_CRITICAL(&gatewayProbeLock_);
    gatewayProbeGeneration_ = gatewayLeaseGeneration_;
    gatewayProbeInFlight_ = true;

    err = esp_ping_start(handle);
    if (err != ESP_OK)
    {
        gatewayProbeInFlight_ = false;
        esp_ping_delete_session(handle);
        log_.print(F("Could not start Wi-Fi gateway probe: "));
        log_.println(esp_err_to_name(err));
        return false;
    }

    return true;
}

void WiFiPortalService::onGatewayPingSuccess(esp_ping_handle_t, void *args)
{
    WiFiPortalService *service = static_cast<WiFiPortalService *>(args);
    portENTER_CRITICAL(&service->gatewayProbeLock_);
    service->gatewayProbeSucceeded_ = true;
    portEXIT_CRITICAL(&service->gatewayProbeLock_);
}

void WiFiPortalService::onGatewayPingTimeout(esp_ping_handle_t, void *)
{
}

void WiFiPortalService::onGatewayPingEnd(esp_ping_handle_t handle, void *args)
{
    WiFiPortalService *service = static_cast<WiFiPortalService *>(args);
    esp_ping_delete_session(handle);

    portENTER_CRITICAL(&service->gatewayProbeLock_);
    service->gatewayProbeResultGeneration_ = service->gatewayProbeGeneration_;
    service->gatewayProbeFinished_ = true;
    portEXIT_CRITICAL(&service->gatewayProbeLock_);
}
