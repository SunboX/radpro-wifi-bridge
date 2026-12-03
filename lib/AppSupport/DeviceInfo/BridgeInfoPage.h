/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <WiFiManager.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include "Publishing/PublisherHealth.h"

/**
 * Portal HTTP handlers for bridge diagnostics (`/bridge.json`): chip and heap
 * state, stall diagnostics, DNS resolver counters, Wi-Fi state and publisher
 * health. Handlers run on the Arduino loop task inside WiFiPortalService
 * request processing.
 */
class BridgeInfoPage
{
public:
    /**
     * All references must outlive this object.
     *
     * @param openSenseMapHealth  OpenSenseMap publisher health.
     * @param gmcMapHealth        GMCMap publisher health.
     * @param radmonHealth        Radmon publisher health.
     * @param openRadiationHealth OpenRadiation publisher health.
     * @param safecastHealth      Safecast publisher health.
     */
    BridgeInfoPage(const PublisherHealth &openSenseMapHealth,
                   const PublisherHealth &gmcMapHealth,
                   const PublisherHealth &radmonHealth,
                   const PublisherHealth &openRadiationHealth,
                   const PublisherHealth &safecastHealth);

    /**
     * Serves `/portal/bridge-info.html` from LittleFS (HTTP 500 if missing).
     * Reads the whole file into RAM before sending. The portal currently
     * serves this page through its template renderer instead.
     *
     * @param manager Portal whose web server answers; null or a manager without
     *                a server does nothing.
     */
    void handlePage(WiFiManager *manager);

    /**
     * Sends collectJson() as `application/json`.
     *
     * @param manager Portal whose web server answers; null or a manager without
     *                a server does nothing.
     */
    void handleJson(WiFiManager *manager);

private:
    /**
     * Builds the diagnostics document. Absent IP address, RSSI and empty
     * publisher status strings are emitted as JSON null.
     *
     * @return JSON object text.
     */
    String collectJson() const;

    const PublisherHealth &openSenseMapHealth_;
    const PublisherHealth &gmcMapHealth_;
    const PublisherHealth &radmonHealth_;
    const PublisherHealth &openRadiationHealth_;
    const PublisherHealth &safecastHealth_;
};
