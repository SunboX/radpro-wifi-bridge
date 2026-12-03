/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <array>

/** Base LED pattern selected by BridgeDiagnostics::updateLedStatus(). */
enum class LedMode
{
    Booting,
    WaitingForStart,
    WifiConnecting,
    WifiConnected,
    DeviceReady,
    Error
};

/** Short colour pulse overlaid on the base mode. */
enum class LedPulse
{
    None,
    MqttSuccess,
    MqttFailure
};

/**
 * Latched fault codes, blinked as one red flash followed by `code` orange
 * flashes. Lower values take priority. The numeric values are user-visible
 * (README LED fault table); append new codes before FaultCount only.
 */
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
 * Drives the onboard WS2812 RGB LED (`RGB_BUILTIN`) through neopixelWrite().
 * Shows the highest-priority latched fault, otherwise the base mode with an
 * optional pulse. Faults auto-clear 120 s after their last activation.
 *
 * Not synchronized: update() runs on the Arduino loop task, while
 * activateFault()/clearFault() are also called from DeviceManager callbacks on
 * the USB CDC task.
 */
class LedController
{
public:
    /** Turns the LED off. Call once during setup. */
    void begin();

    /**
     * @param mode New base mode; shown on the next update() unless a fault is active.
     */
    void setMode(LedMode mode);

    /**
     * Shows @p pulse instead of the base mode (except LedMode::Error) until the
     * duration has elapsed. Replaces any running pulse.
     *
     * @param pulse      Pulse colour; LedPulse::None ends the pulse at the next update().
     * @param durationMs Pulse length (ms). Defaults to 200.
     */
    void triggerPulse(LedPulse pulse, uint32_t durationMs = 200);

    /**
     * Expires old faults and writes the current colour to the LED. Call every
     * Arduino loop iteration; non-blocking.
     */
    void update();

    /**
     * @param brightness Base channel intensity (0..255); modes and pulses use up
     *                   to 3x this value, wrapping modulo 256. Default 8.
     */
    void setBrightness(uint8_t brightness) { brightness_ = brightness; }

    /**
     * Latches @p code and restarts its 120 s auto-clear timer. Restarts the blink
     * pattern when it becomes or already is the shown fault.
     *
     * @param code Fault to latch; FaultCode::None and out-of-range values are ignored.
     */
    void activateFault(FaultCode code);

    /**
     * Clears @p code; restarts the blink pattern if it was the shown fault.
     *
     * @param code Fault to clear; FaultCode::None and out-of-range values are ignored.
     */
    void clearFault(FaultCode code);

    /** Clears every latched fault. */
    void clearAllFaults();

    /**
     * @return True while any fault is latched.
     */
    bool hasFault() const;

    /**
     * @return Lowest-numbered latched fault, or FaultCode::None.
     */
    FaultCode currentFault() const;

    /**
     * @return Current base mode (for log output and tests).
     */
    LedMode currentModeForDebug() const { return mode_; }

private:
    struct Color
    {
        uint8_t r;
        uint8_t g;
        uint8_t b;
    };

    /**
     * @param mode Base mode.
     * @param now  Current `millis()` timestamp (ms), selects the blink phase.
     * @return Colour for @p mode at @p now.
     */
    Color colorForMode(LedMode mode, uint32_t now) const;

    /**
     * @param pulse Pulse type.
     * @return Pulse colour (green for success, red for failure, off for None).
     */
    Color colorForPulse(LedPulse pulse) const;

    /**
     * Writes @p color to the LED unless it equals the last written colour.
     *
     * @param color Colour to show.
     */
    void applyColor(const Color &color);

    /** Restarts the fault blink sequence from its first step. */
    void resetFaultPattern();

    /**
     * Clears faults activated at least 120 s ago (wraparound-safe).
     *
     * @param now Current `millis()` timestamp (ms).
     */
    void expireFaults(uint32_t now);

    /**
     * Advances the fault blink sequence: one red flash, @p code orange flashes
     * (320 ms on, 250 ms off), then a 900 ms pause.
     *
     * @param now  Current `millis()` timestamp (ms).
     * @param code Fault to show; FaultCode::None does nothing.
     */
    void updateFaultPattern(uint32_t now, FaultCode code);

    LedMode mode_ = LedMode::Booting;
    LedPulse pulse_ = LedPulse::None;
    uint32_t pulseEndMs_ = 0;
    uint8_t brightness_ = 8;
    Color lastColor_{0, 0, 0};
    std::array<bool, static_cast<size_t>(FaultCode::FaultCount)> faultActive_{};
    std::array<uint32_t, static_cast<size_t>(FaultCode::FaultCount)> faultActivatedAtMs_{};
    uint8_t faultStep_ = 0;
    uint32_t faultNextMs_ = 0;
};
