/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <vector>
#include <utility>
#include "DeviceManager.h"
#include "UsbCdcHost.h"
#include "Led/LedController.h"
#include "Logging/DebugLogStream.h"
#include "Mqtt/MqttPublisher.h"
#include "OpenSenseMap/OpenSenseMapPublisher.h"
#include "GmcMap/GmcMapPublisher.h"
#include "Radmon/RadmonPublisher.h"

/**
 * Starts the USB host and the network publishers once Wi-Fi is connected and
 * the clock is synchronized. Retries a failed USB host start with back-off
 * (10 s when no USB device/VBUS is found, 3 s for other errors). Used only from
 * the Arduino loop task.
 */
class PeripheralStarter
{
public:
    /**
     * Stores references to the components it starts; all must outlive this
     * object.
     *
     * @param deviceManager   Detector command client to configure before USB starts.
     * @param usbHost         USB CDC host to start.
     * @param mqtt            MQTT publisher to begin after USB started.
     * @param osem            OpenSenseMap publisher to begin after USB started.
     * @param gmc             GMCMap publisher to begin after USB started.
     * @param radmon          Radmon publisher to begin after USB started.
     * @param led             LED controller for the USB interface fault code.
     * @param log             Debug log sink.
     * @param allowEarlyStart True to print the serial console start hint.
     * @param firmwareVersion Bridge firmware version for MQTT; must be a
     *                        string with static lifetime.
     */
    PeripheralStarter(DeviceManager &deviceManager,
                      UsbCdcHost &usbHost,
                      MqttPublisher &mqtt,
                      OpenSenseMapPublisher &osem,
                      GmcMapPublisher &gmc,
                      RadmonPublisher &radmon,
                      LedController &led,
                      DebugLogStream &log,
                      bool allowEarlyStart,
                      const char *firmwareVersion);

    /**
     * Starts the peripherals once both preconditions hold and no retry
     * back-off is pending. On USB host failure, logs the error only when it
     * changed, latches FaultCode::UsbInterfaceFailure unless the error is
     * ESP_ERR_NOT_FOUND, and schedules the next attempt. After success, begins
     * the publishers and becomes a no-op. Blocking time is that of
     * UsbCdcHost::begin() and the publishers' begin() calls.
     *
     * @param wifiConnected   True while the station is connected.
     * @param timeSynced      True once TimeSync reports a synchronized clock.
     * @param vidPidAllowlist USB (VID, PID) pairs the host may open.
     */
    void startIfNeeded(bool wifiConnected, bool timeSynced, const std::vector<std::pair<uint16_t, uint16_t>> &vidPidAllowlist);

    /**
     * @return True after the USB host and publishers were started successfully.
     */
    bool started() const { return started_; }

private:
    DeviceManager &deviceManager_;
    UsbCdcHost &usbHost_;
    MqttPublisher &mqtt_;
    OpenSenseMapPublisher &osem_;
    GmcMapPublisher &gmc_;
    RadmonPublisher &radmon_;
    LedController &led_;
    DebugLogStream &log_;
    bool allowEarlyStart_;
    const char *firmwareVersion_;
    bool started_ = false;
    unsigned long lastUsbRetryMs_ = 0;
    unsigned long nextUsbRetryAtMs_ = 0;
    esp_err_t lastUsbErr_ = ESP_OK;
};
