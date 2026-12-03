// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <Arduino.h>

// Forward declarations (Arduino.h usually declares these, but this is explicit)
void setup();
void loop();

/**
 * ESP-IDF application entry point. Initializes the Arduino-ESP32 runtime, runs
 * the sketch `setup()` once and then calls `loop()` forever on the ESP-IDF main
 * task. Never returns.
 */
extern "C" void app_main(void)
{
    // Initialize Arduino (pins, serial, timers, etc.)
    initArduino();

    // Run your Arduino sketch entry points
    setup();
    for (;;)
    {
        loop();
        // Yield so other FreeRTOS tasks (IDF + yours) can run
        delay(1); // or: vTaskDelay(1);
    }
}
