/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "ConfigPortal/WiFiPortalServiceInternal.h"
#include "ConfigPortal/WiFiReconnectPolicy.h"
#include "Network/WiFiOutageRecorder.h"

#include <Arduino.h>
#include <esp_wifi.h>
#include <utility>
#include <vector>
#include "Runtime/MillisDeadline.h"

namespace WiFiPortalServiceDetail
{
const char kPortalHeadElement[] =
    "<link rel=\"icon\" href=\"/favicon.ico\" sizes=\"16x16 32x32 48x48\">"
    "<link rel=\"icon\" href=\"/portal/icon.svg\" type=\"image/svg+xml\" sizes=\"any\">"
    "<link rel=\"apple-touch-icon\" href=\"/portal/apple-touch-icon.png\">"
    "<link rel=\"mask-icon\" href=\"/portal/safari-pinned-tab.svg\" color=\"#b87813\">"
    "<style>"
    ".wrap > h1::before{content:'';display:block;width:56px;height:56px;"
    "margin-bottom:12px;background:url('/portal/icon.svg') center/contain no-repeat;}"
    "html.portal-subtitle-pending body .wrap > h3{visibility:hidden;}"
    "html.portal-subtitle-ready body .wrap > h3{visibility:visible;}"
    "</style>"
    "<script src=\"/portal/portal-head-bootstrap.js\"></script>";
} // namespace WiFiPortalServiceDetail

WiFiPortalService::WiFiPortalService(AppConfig &config,
                                     AppConfigStore &store,
                                     DeviceInfoStore &info,
                                     DebugLogStream &logPort,
                                     LedController &led,
                                     const PublisherHealth &openSenseMapHealth,
                                     const PublisherHealth &gmcMapHealth,
                                     const PublisherHealth &radmonHealth,
                                     const PublisherHealth &openRadiationHealth,
                                     const PublisherHealth &safecastHealth)
    : config_(config),
      store_(store),
      deviceInfo_(info),
      deviceInfoPage_(info),
      bridgeInfoPage_(openSenseMapHealth, gmcMapHealth, radmonHealth, openRadiationHealth, safecastHealth),
      manager_(),
      log_(logPort),
      led_(led),
      openRadiationHealth_(openRadiationHealth),
      paramsAttached_(false),
      lastStatus_(WL_NO_SHIELD),
      wifiEventId_(0),
      lastIp_(),
      hasLoggedIp_(false),
      loggingEnabled_(false),
      pendingReconnect_(false),
      lastReconnectAttemptMs_(0),
      waitingForIpSinceMs_(0),
      portalPsDisabled_(false),
      previousPsType_(WIFI_PS_MIN_MODEM)
{
}

void WiFiPortalService::begin()
{
    ensureCsrfToken();
    manager_.setDebugOutput(true);
    // maintain() drives reconnects through WiFiReconnectPolicy; the framework's own auto-reconnect would race it.
    manager_.setWiFiAutoReconnect(false);
    WiFi.setAutoReconnect(false);
    manager_.setClass("invert");
    manager_.setConnectTimeout(10); // seconds
    manager_.setConnectRetries(1);
    manager_.setTitle("RadPro WiFi Bridge Configuration");
    manager_.setCustomHeadElement(WiFiPortalServiceDetail::kPortalHeadElement);
    manager_.setAPStaticIPConfig(IPAddress(192, 168, 4, 1), IPAddress(192, 168, 4, 1), IPAddress(255, 255, 255, 0));
    manager_.setWiFiAPChannel(1);
    std::vector<const char *> menuEntries = {"wifi", "custom"};
    manager_.setMenu(menuEntries);
    log_.print(F("WiFi portal menu tokens: "));
    for (size_t i = 0; i < menuEntries.size(); ++i)
    {
        log_.print(menuEntries[i]);
        if (i + 1 < menuEntries.size())
        {
            log_.print(F(", "));
        }
    }
    log_.println();
    wifiEventId_ = WiFi.onEvent([this](WiFiEvent_t event, WiFiEventInfo_t info)
                                { handleWiFiEvent(event, info); });
    attachParameters();
    refreshParameters();
    logStatusIfNeeded();
    dumpFilesystemContents(F("WiFiPortalService begin"));
    logPortalState("begin");
}

void WiFiPortalService::setOtaStartCallback(std::function<void()> cb)
{
    onOtaStart_ = std::move(cb);
}

void WiFiPortalService::setSafecastPublisher(SafecastPublisher &publisher)
{
    safecastPublisher_ = &publisher;
}

void WiFiPortalService::notifyOtaStart()
{
    if (otaHooksFired_)
    {
        return;
    }
    otaHooksFired_ = true;
    if (onOtaStart_)
    {
        onOtaStart_();
    }
}

bool WiFiPortalService::connect(bool forcePortal)
{
    log_.print(F("WiFiPortalService::connect(forcePortal="));
    log_.print(forcePortal ? F("true") : F("false"));
    log_.println(F(") invoked."));
    logPortalState("connect(start)");

    refreshParameters();

    bool haveStoredCredentials = hasStoredCredentials();
    bool connected = false;
    if (!forcePortal && !haveStoredCredentials)
    {
        forcePortal = true;
        log_.println(F("No saved Wi-Fi credentials detected; forcing configuration portal."));
    }

    onboardingMode_ = forcePortal && !haveStoredCredentials;

    const bool recoveryPortal = forcePortal && haveStoredCredentials;

    if (forcePortal)
    {
        String apName = config_.deviceName.length() ? config_.deviceName : String("RadPro WiFi Bridge");
        apName += " Setup";
        log_.print(F("Starting Wi-Fi configuration portal with SSID '"));
        log_.print(apName);
        log_.println(F("'"));
        if (onboardingMode_)
        {
            log_.println(F("Onboarding: switching to AP-only mode to keep the captive portal stable."));
            prepareConfigPortalAp(apName);
        }
        // 0 = no timeout. Onboarding blocks until credentials arrive; the recovery portal runs in the background.
        manager_.setConfigPortalTimeout(0);
        manager_.setConfigPortalBlocking(!recoveryPortal);
        connected = manager_.startConfigPortal(apName.c_str());
        if (recoveryPortal && manager_.getConfigPortalActive())
        {
            pendingReconnect_ = true;
            lastReconnectAttemptMs_ = 0;
            waitingForIpSinceMs_ = 0;
            log_.println(F("Configuration portal running in background; stored Wi-Fi credentials will be retried."));
        }
        else
        {
            log_.println(connected ? F("Configuration portal completed (credentials supplied).") : F("Configuration portal exited without connection."));
        }
        logPortalState("after startConfigPortal");
    }
    else
    {
        manager_.setConfigPortalTimeout(30); // seconds; WiFiManager restarts the timer on portal web activity
        manager_.setConfigPortalBlocking(true);
        log_.println(F("Attempting Wi-Fi autoConnect()…"));
        connected = manager_.autoConnect(config_.deviceName.c_str());
        log_.println(connected ? F("autoConnect() succeeded.") : F("autoConnect() failed or timed out."));
        if (!connected)
        {
            logPortalState("autoConnect failed");
        }
    }

    const bool portalRunningForRecovery = recoveryPortal && manager_.getConfigPortalActive();
    if (!connected && !portalRunningForRecovery)
    {
        led_.activateFault(FaultCode::WifiPortalStuck);
        log_.println(F("WiFiPortalService::connect() returning failure."));
        return false;
    }

    logStatusIfNeeded();
    if (WiFi.status() == WL_CONNECTED)
    {
        onboardingMode_ = false;
        IPAddress ip = WiFi.localIP();
        if (ip != IPAddress(0, 0, 0, 0))
        {
            IPAddress gw = WiFi.gatewayIP();
            IPAddress mask = WiFi.subnetMask();
            logConnectionDetails(ip, gw, mask);
            lastIp_ = ip;
            hasLoggedIp_ = true;
            led_.clearFault(FaultCode::WifiPortalStuck);
            led_.clearFault(FaultCode::WifiDhcpFailure);
            led_.clearFault(FaultCode::PortalReconnectFailed);
            led_.clearFault(FaultCode::WifiAuthFailure);
        }
    }
    return true;
}

void WiFiPortalService::maintain()
{
    WiFiOutageRecorder::service();
    // The driver's state, not WiFi.status(): see WiFiReconnectPolicy::isStationOnline().
    const bool connected = stationOnline();
    const unsigned long now = millis();
    bool configPortalActive = manager_.getConfigPortalActive();
    bool webPortalActive = manager_.getWebPortalActive();
    bool haveStoredCredentials = hasStoredCredentials();
    if (onboardingMode_ && haveStoredCredentials)
    {
        onboardingMode_ = false;
        if (!configPortalActive && !connected)
        {
            pendingReconnect_ = true;
            lastReconnectAttemptMs_ = 0;
        }
    }
    const bool onboarding = onboardingMode_ || !haveStoredCredentials;

    if (connected && configPortalActive && !onboarding)
    {
        log_.println(F("Wi-Fi reconnected; stopping configuration portal."));
        manager_.stopConfigPortal();
        configPortalActive = manager_.getConfigPortalActive();
        webPortalActive = manager_.getWebPortalActive();
        logPortalState("stopConfigPortalAfterReconnect");
    }

    if (connected)
    {
        if (!configPortalActive && !webPortalActive)
        {
            refreshParameters();
            if (!menuHtml_.length())
            {
                log_.println(F("Menu HTML empty prior to portal start; attempting reload."));
                ensureMenuHtmlLoaded();
            }
            log_.print(F("Starting Wi-Fi web portal; menu bytes="));
            log_.print(menuHtml_.length());
            log_.print(F(" routes registered="));
            log_.println(routesRegistered_ ? F("true") : F("false"));
            manager_.startWebPortal();
            log_.println(manager_.getWebPortalActive() ? F("Wi-Fi web portal started.") : F("Wi-Fi web portal inactive after start request."));
            logPortalState("startWebPortal");
        }
    }
    else
    {
        // Stay in AP/config portal when not connected or when onboarding (no creds).
        if (webPortalActive && (configPortalActive || onboarding))
        {
            // Keep the portal running for setup; do not stop.
            logPortalState("webPortalActive-keep");
        }
        else if (webPortalActive)
        {
            log_.println(F("Stopping Wi-Fi web portal (station disconnected)."));
            manager_.stopWebPortal();
            logPortalState("stopWebPortal");
        }
        else if (!webPortalActive && onboarding && !configPortalActive)
        {
            // Edge case: lost credentials or first boot – ensure portal is available.
            ensureMenuHtmlLoaded();
            log_.println(F("Starting Wi-Fi web portal for onboarding (no credentials detected)."));
            manager_.startWebPortal();
            logPortalState("startWebPortalOnboarding");
        }
    }

    logStatusIfNeeded();

    if (waitingForIpSinceMs_ > 0 &&
        !WiFiReconnectPolicy::isConnectionAttemptInFlight(now, waitingForIpSinceMs_))
    {
        waitingForIpSinceMs_ = 0;
        led_.activateFault(FaultCode::WifiDhcpFailure);
        log_.println(F("Wi-Fi connection attempt timed out while waiting for an IP address."));
    }

    const bool retrySuppressed =
        WiFiReconnectPolicy::shouldSuppressRetry(configPortalActive, onboarding, haveStoredCredentials);
    const bool attemptInFlight = WiFiReconnectPolicy::isConnectionAttemptInFlight(now, waitingForIpSinceMs_);
    // Sampled again: starting or stopping the web portal above can take long enough for the link to change.
    const bool online = stationOnline();

    // Nothing else reconnects the station (ESP-IDF never does, the Arduino auto-reconnect is disabled in
    // begin()), so an offline station must never rest without a pending reconnect.
    if (!pendingReconnect_ && WiFiReconnectPolicy::shouldScheduleReconnect(online, attemptInFlight, retrySuppressed))
    {
        pendingReconnect_ = true;
        log_.println(F("Wi-Fi station offline with no reconnect pending; scheduling one."));
    }

    if (pendingReconnect_)
    {
        if (retrySuppressed)
        {
            pendingReconnect_ = false;
            lastReconnectAttemptMs_ = 0;
            waitingForIpSinceMs_ = 0;
            log_.println(F("Reconnect suppressed while captive portal is active/onboarding."));
        }
        else
        {
            switch (WiFiReconnectPolicy::pendingReconnectStep(
                attemptInFlight, online, WiFiReconnectPolicy::isRetryDue(now, lastReconnectAttemptMs_)))
            {
            case WiFiReconnectPolicy::PendingReconnectStep::Wait:
                // Association/reconnect is in progress. Give DHCP time to emit GOT_IP.
                break;
            case WiFiReconnectPolicy::PendingReconnectStep::Complete:
                pendingReconnect_ = false;
                lastReconnectAttemptMs_ = 0;
                waitingForIpSinceMs_ = 0;
                hasLoggedIp_ = false;
                logStatusIfNeeded();
                log_.println("Wi-Fi reconnect complete.");
                led_.clearFault(FaultCode::PortalReconnectFailed);
                break;
            case WiFiReconnectPolicy::PendingReconnectStep::Retry:
                attemptReconnect();
                // The attempt only starts here; its result arrives through handleWiFiEvent().
                led_.activateFault(FaultCode::PortalReconnectFailed);
                break;
            case WiFiReconnectPolicy::PendingReconnectStep::Hold:
                break;
            }
        }
    }

    maintainGatewayMonitor(connected);

    if (restartScheduled_)
    {
        if (!MillisDeadline::pending(millis(), restartAtMs_))
        {
            log_.println(F("Restarting device to apply configuration changes."));
            delay(100);
            ESP.restart();
        }
    }
}

void WiFiPortalService::process()
{
    if (manager_.getWebPortalActive() || manager_.getConfigPortalActive())
    {
        manager_.process();
    }
}

void WiFiPortalService::syncIfRequested()
{
    if (store_.consumeSaveRequest())
    {
        log_.println(F("Ignoring deprecated WiFiManager parameter save request; app settings use dedicated portal routes."));
    }
}

void WiFiPortalService::dumpStatus()
{
    logStatus();
    logPortalState("dumpStatus");
}

void WiFiPortalService::enableStatusLogging()
{
    if (loggingEnabled_)
    {
        return;
    }

    loggingEnabled_ = true;
    hasLoggedIp_ = false;
    logStatus();
}

void WiFiPortalService::refreshParameters()
{
    manager_.setHostname(config_.deviceName.c_str());
    attachParameters();
}

bool WiFiPortalService::hasStoredCredentials() const
{
    wifi_config_t conf;
    if (esp_wifi_get_config(WIFI_IF_STA, &conf) == ESP_OK)
    {
        if (conf.sta.ssid[0] != 0)
        {
            return true;
        }
    }

    if (WiFi.SSID().length())
    {
        return true;
    }
    if (WiFi.psk().length())
    {
        return true;
    }
    return false;
}

void WiFiPortalService::prepareConfigPortalAp(const String &ssid)
{
    pendingReconnect_ = false;
    lastReconnectAttemptMs_ = 0;
    waitingForIpSinceMs_ = 0;
    log_.print(F("Preparing config portal AP for SSID '"));
    log_.print(ssid);
    log_.println(F("' (manager will start AP)."));
}

void WiFiPortalService::scheduleRestart(const char *reason)
{
    restartScheduled_ = true;
    restartAtMs_ = MillisDeadline::after(millis(), 1500);
    log_.print(F("Restart scheduled"));
    if (reason && reason[0])
    {
        log_.print(F(" ("));
        log_.print(reason);
        log_.print(F(")"));
    }
    log_.println(F("."));
}

void WiFiPortalService::disablePortalPowerSave()
{
    if (portalPsDisabled_)
    {
        return;
    }

    wifi_ps_type_t current;
    if (esp_wifi_get_ps(&current) == ESP_OK)
    {
        previousPsType_ = current;
    }

    if (esp_wifi_set_ps(WIFI_PS_NONE) == ESP_OK)
    {
        portalPsDisabled_ = true;
        log_.println("Wi-Fi power save disabled for captive portal.");
        esp_wifi_set_max_tx_power(78); // ~19.5 dBm (esp_wifi uses 0.25 dBm units)
    }
}

void WiFiPortalService::restorePortalPowerSave()
{
    if (!portalPsDisabled_)
    {
        return;
    }

    if (esp_wifi_set_ps(previousPsType_) == ESP_OK)
    {
        log_.println("Wi-Fi power save restored.");
    }
    portalPsDisabled_ = false;
}
