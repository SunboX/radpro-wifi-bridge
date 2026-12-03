// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "BridgeDiagnostics.h"
#include "Led/LedController.h"
#include "WiFi.h"

/**
 * Maps a PubSubClient connect state to the LED fault it should latch. Defined in lib/AppSupport/Mqtt/MqttFaultPolicy.cpp.
 * @param state PubSubClient::state() value, for example 5 (MQTT_CONNECT_UNAUTHORIZED) or negative transport errors.
 * @return The fault to latch, or FaultCode::None for transient states.
 */
FaultCode faultCodeForMqttConnectState(int state);

/** Print sink that collects diagnostics log output in memory. */
class BufferPrint : public Print
{
public:
    /**
     * Appends one byte to the buffer.
     * @param ch Byte to append.
     * @return Always 1.
     */
    size_t write(uint8_t ch) override
    {
        buffer_.push_back(static_cast<char>(ch));
        return 1;
    }

    /**
     * Returns everything written so far.
     * @return Reference to the internal buffer, valid while this object lives.
     */
    const std::string &buffer() const
    {
        return buffer_;
    }

private:
    std::string buffer_;
};

/** An MQTT error does not switch the LED away from DeviceReady while Wi-Fi and the detector are healthy. */
static void testMqttErrorDoesNotOverrideHealthyBridge()
{
    BufferPrint log;
    LedController led;
    BridgeDiagnostics diagnostics(log, led);

    WiFi.setStatus(WL_CONNECTED);
    diagnostics.updateLedStatus(true, false, true, true);

    assert(led.currentModeForDebug() == LedMode::DeviceReady);
}

/** An MQTT error does not switch the LED away from WifiConnected while Wi-Fi is up and no detector is ready. */
static void testMqttErrorDoesNotOverrideWifiConnectedIdleBridge()
{
    BufferPrint log;
    LedController led;
    BridgeDiagnostics diagnostics(log, led);

    WiFi.setStatus(WL_CONNECTED);
    diagnostics.updateLedStatus(true, false, true, false);

    assert(led.currentModeForDebug() == LedMode::WifiConnected);
}

/** Only an MQTT authorization rejection (PubSubClient state 5) maps to a latched fault; transient connection states map to none. */
static void testOnlyMqttAuthFailureStaysLatched()
{
    assert(faultCodeForMqttConnectState(5) == FaultCode::MqttAuthFailure);
    assert(faultCodeForMqttConnectState(-2) == FaultCode::None);
    assert(faultCodeForMqttConnectState(-3) == FaultCode::None);
    assert(faultCodeForMqttConnectState(-4) == FaultCode::None);
}

/**
 * Runs the bridge LED policy tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testMqttErrorDoesNotOverrideHealthyBridge();
    testMqttErrorDoesNotOverrideWifiConnectedIdleBridge();
    testOnlyMqttAuthFailureStaysLatched();
    std::cout << "bridge LED policy tests passed\n";
    return 0;
}
