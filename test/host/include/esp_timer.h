// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cstdint>

/** Controllable uptime in microseconds behind esp_timer_get_time(); tests assign it directly. */
inline int64_t g_test_uptime_us = 0;

/**
 * Stands in for the ESP-IDF `esp_timer_get_time()` uptime clock.
 * @return The test-controlled value of g_test_uptime_us in microseconds; it only changes when a test changes it.
 */
inline int64_t esp_timer_get_time()
{
    return g_test_uptime_us;
}
