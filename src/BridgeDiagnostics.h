/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include "Led/LedController.h"
#include "esp_log.h"

/**
 * Bridge-level diagnostics: echoes DeviceManager status lines and raw USB bytes
 * to the debug log, maps well-known status lines to LED fault codes, controls
 * the ESP-IDF USB log verbosity, and derives the base LED mode.
 *
 * Not internally synchronized. DeviceManager invokes handleLine() and
 * handleRaw() from the USB CDC callback task as well as from the Arduino loop
 * task; the other methods run on the Arduino loop task.
 */
class BridgeDiagnostics
{
public:
    /**
     * Creates the diagnostics helper. USB debug logging starts in the state
     * selected by the `USB_DEBUG_LOGS_ENABLED` build flag (default off).
     *
     * @param log Debug output sink; must outlive this object.
     * @param led LED controller that receives fault codes and modes; must
     *            outlive this object.
     */
    BridgeDiagnostics(Print &log, LedController &led);

    /**
     * Applies the initial ESP-IDF USB log levels without announcing them.
     * Call once from `setup()`.
     */
    void initialize();

    /**
     * Logs one DeviceManager status line and updates LED faults for the lines
     * that signal USB attach/detach, a received device ID, or a received tube
     * sensitivity. Matching is by line prefix ("USB device CONNECTED",
     * "USB device DISCONNECTED", "Device ID:", "Tube Sensitivity:").
     *
     * @param line Status line without line terminator.
     */
    void handleLine(const String &line);

    /**
     * Logs a raw USB receive buffer as space-separated hex bytes. Called only
     * while DeviceManager raw logging is enabled.
     *
     * @param data Received bytes; may be null, in which case nothing is logged.
     * @param len  Number of bytes in @p data; 0 logs nothing.
     */
    void handleRaw(const uint8_t *data, size_t len);

    /**
     * Switches verbose ESP-IDF logging for the USB host, CDC-ACM and CH34x tags
     * on or off. Does nothing when the state does not change. Not persisted.
     *
     * @param enabled  True for INFO-level USB logs, false for the quiet defaults.
     * @param announce True to print a confirmation line to the debug log.
     */
    void setUsbDebugEnabled(bool enabled, bool announce = true);

    /** Inverts the USB debug logging state and announces the new state. */
    void toggleUsbDebug() { setUsbDebugEnabled(!usb_debug_enabled_, true); }

    /**
     * @return True while verbose USB debug logging is enabled.
     */
    bool usbDebugEnabled() const { return usb_debug_enabled_; }

    /**
     * Selects the base LED mode from the bridge state. Priority order: not yet
     * running, device error, Wi-Fi not connected, device not ready, ready.
     * Active fault codes and pulses in LedController still override the mode.
     *
     * @param running     True once the startup delay has elapsed.
     * @param deviceError True while a detector command or activity fault is active.
     * @param mqttError   Unused; MQTT failures are signalled through LED pulses.
     * @param deviceReady True after a valid detector identity reply.
     */
    void updateLedStatus(bool running, bool deviceError, bool mqttError, bool deviceReady);

private:
    /**
     * Writes the ESP-IDF log levels for the USB tags according to
     * `usb_debug_enabled_` (INFO when enabled; NONE for `cdc_acm_ops` and WARN
     * for the rest when disabled).
     *
     * @param announce True to print the new state to the debug log.
     */
    void applyUsbLogLevels(bool announce);

    Print &log_;
    LedController &led_;
    bool usb_debug_enabled_;
};
