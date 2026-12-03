/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>

/** Mirror of the firmware `LedMode` enum in lib/AppSupport/Led/LedController.h; keep both in sync. */
enum class LedMode
{
    Booting,
    WaitingForStart,
    WifiConnecting,
    WifiConnected,
    DeviceReady,
    Error
};

/** Mirror of the firmware `LedPulse` enum; keep both in sync. */
enum class LedPulse
{
    None,
    MqttSuccess,
    MqttFailure
};

/** Mirror of the firmware `FaultCode` enum; keep the order in sync because values are numeric codes. */
enum class FaultCode : uint8_t
{
    None = 0,
    NvsLoadFailure,
    NvsWriteFailure,
    WifiAuthFailure,
    WifiDhcpFailure,
    WifiPortalStuck,
    MqttUnreachable,
    MqttAuthFailure,
    MqttConnectionReset,
    MqttDiscoveryTooLarge,
    UsbDeviceGone,
    UsbInterfaceFailure,
    UsbHandshakeUnsupported,
    DeviceIdTimeout,
    CommandTimeout,
    MissingSensitivity,
    PortalReconnectFailed,
    PortalHeapExhausted,
    LedStateStuck,
    BuildSizeExceeded,
    UploadPortMissing,
    HaDiscoveryStale,
    HaRetainMissing,
    PowerBrownout,
    WatchdogReset,
    FaultCount
};

/**
 * Host stand-in for the firmware `LedController`, which drives the status NeoPixel.
 *
 * Records the last requested mode and the last activated and cleared fault instead of blinking the LED.
 * Unlike the real controller it does not track which faults are active (no hasFault()/currentFault()).
 * led_controller_test puts lib/AppSupport first on the include path to test the real class instead.
 */
class LedController
{
public:
    /**
     * Records the requested LED mode.
     * @param mode Mode to report from currentModeForDebug().
     */
    void setMode(LedMode mode)
    {
        mode_ = mode;
    }

    /**
     * Records a fault activation.
     * @param code Fault to report from lastActivatedFault().
     */
    void activateFault(FaultCode code)
    {
        lastActivatedFault_ = code;
    }

    /**
     * Records a fault clear.
     * @param code Fault to report from lastClearedFault().
     */
    void clearFault(FaultCode code)
    {
        lastClearedFault_ = code;
    }

    /**
     * Returns the last mode passed to setMode().
     * @return The recorded mode; LedMode::Booting initially.
     */
    LedMode currentModeForDebug() const
    {
        return mode_;
    }

    /**
     * Returns the last fault passed to activateFault(). Host-only helper.
     * @return The recorded fault; FaultCode::None initially.
     */
    FaultCode lastActivatedFault() const
    {
        return lastActivatedFault_;
    }

    /**
     * Returns the last fault passed to clearFault(). Host-only helper.
     * @return The recorded fault; FaultCode::None initially.
     */
    FaultCode lastClearedFault() const
    {
        return lastClearedFault_;
    }

private:
    LedMode mode_ = LedMode::Booting;
    FaultCode lastActivatedFault_ = FaultCode::None;
    FaultCode lastClearedFault_ = FaultCode::None;
};
