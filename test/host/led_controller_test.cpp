// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>

#include "Arduino.h"
#include "Led/LedController.h"

/** In Error mode an MQTT success pulse is suppressed and the LED keeps the error color (red at least as bright as green, no blue). */
static void testErrorModeSuppressesGreenPulse()
{
    LedController led;
    led.begin();

    setMillis(1000);
    led.setMode(LedMode::Error);
    led.triggerPulse(LedPulse::MqttSuccess, 150);
    led.update();

    assert(g_neopixel_r > 0);
    assert(g_neopixel_g > 0);
    assert(g_neopixel_b == 0);
    assert(g_neopixel_r >= g_neopixel_g);
}

/** In DeviceReady mode an MQTT success pulse lights the LED pure green. */
static void testHealthyModeKeepsGreenPulse()
{
    LedController led;
    led.begin();

    setMillis(2000);
    led.setMode(LedMode::DeviceReady);
    led.triggerPulse(LedPulse::MqttSuccess, 150);
    led.update();

    assert(g_neopixel_r == 0);
    assert(g_neopixel_g > 0);
    assert(g_neopixel_b == 0);
}

/**
 * Runs the LED controller tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testErrorModeSuppressesGreenPulse();
    testHealthyModeKeepsGreenPulse();
    std::cout << "LED controller tests passed\n";
    return 0;
}
