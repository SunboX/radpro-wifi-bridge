/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <WiFiManager.h>
#include "DeviceInfoStore.h"

/**
 * Portal HTTP handlers for detector information. Handlers run on the Arduino
 * loop task inside WiFiPortalService request processing.
 */
class DeviceInfoPage
{
public:
    /**
     * @param store Detector information source; must outlive this object.
     */
    explicit DeviceInfoPage(DeviceInfoStore &store);

    /**
     * Serves `/portal/device-info.html` from LittleFS (HTTP 500 if missing).
     * Reads the whole file into RAM before sending. The portal currently
     * serves this page through its template renderer instead.
     *
     * @param manager Portal whose web server answers; null or a manager without
     *                a server does nothing.
     */
    void handlePage(WiFiManager *manager);

    /**
     * Sends DeviceInfoStore::toJson() as `application/json`.
     *
     * @param manager Portal whose web server answers; null or a manager without
     *                a server does nothing.
     */
    void handleJson(WiFiManager *manager);

    /**
     * Sends the Prometheus text exposition for `/metrics` (`radpro_info` plus one gauge or
     * counter per known measurement) as `text/plain`.
     *
     * @param manager Portal whose web server answers; null or a manager without
     *                a server does nothing.
     */
    void handlePrometheus(WiFiManager *manager);

private:
    DeviceInfoStore &store_;
};
