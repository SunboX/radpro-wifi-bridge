/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

/** Subset of the Arduino-ESP32 `wl_status_t` station states, with the real numeric values. */
enum wl_status_t
{
    WL_IDLE_STATUS = 0,
    WL_CONNECTED = 3,
    WL_DISCONNECTED = 6
};

/** Host stand-in for the Arduino-ESP32 `WiFiClass`. Only the station status is modeled, and tests set it. */
class WiFiClass
{
public:
    /**
     * Stands in for `WiFi.status()`.
     * @return The status last set with setStatus(); WL_DISCONNECTED initially.
     */
    wl_status_t status() const
    {
        return status_;
    }

    /**
     * Sets the value status() returns. Host-only helper with no real counterpart.
     * @param status Station state to report.
     */
    void setStatus(wl_status_t status)
    {
        status_ = status;
    }

private:
    wl_status_t status_ = WL_DISCONNECTED;
};

/** Global Wi-Fi instance, matching the real `WiFi` object. */
inline WiFiClass WiFi;
