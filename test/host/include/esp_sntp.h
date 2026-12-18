// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cstdint>

// Host stand-in for the parts of ESP-IDF 5.5.5 <esp_sntp.h> that TimeSync uses. The client state
// lives in Arduino.h next to configTime(), which starts the client on the ESP32.
#include <Arduino.h>

/** Time update mode of the SNTP client. */
typedef enum
{
    SNTP_SYNC_MODE_IMMED,
    SNTP_SYNC_MODE_SMOOTH
} sntp_sync_mode_t;

/** Progress of the time synchronization. */
typedef enum
{
    SNTP_SYNC_STATUS_RESET,
    SNTP_SYNC_STATUS_COMPLETED,
    SNTP_SYNC_STATUS_IN_PROGRESS
} sntp_sync_status_t;

/** Mode passed to the last sntp_set_sync_mode() call. */
inline sntp_sync_mode_t g_test_sntp_sync_mode = SNTP_SYNC_MODE_IMMED;
/** Interval in milliseconds passed to the last sntp_set_sync_interval() call; 0 before the first call. */
inline uint32_t g_test_sntp_sync_interval_ms = 0;
/** Status the next sntp_get_sync_status() call returns; tests set it to simulate an NTP answer. */
inline sntp_sync_status_t g_test_sntp_sync_status = SNTP_SYNC_STATUS_RESET;
/** Number of sntp_restart() calls that restarted a running client. */
inline int g_test_sntp_restarts = 0;

/**
 * Stands in for `sntp_set_sync_mode()`; records the mode.
 * @param mode New time update mode.
 */
inline void sntp_set_sync_mode(sntp_sync_mode_t mode)
{
    g_test_sntp_sync_mode = mode;
}

/**
 * Stands in for `sntp_set_sync_interval()`; records the interval.
 * @param interval_ms Time between two synchronizations in milliseconds.
 */
inline void sntp_set_sync_interval(uint32_t interval_ms)
{
    g_test_sntp_sync_interval_ms = interval_ms;
}

/**
 * Stands in for `sntp_get_sync_status()`. Like the real call, it reports COMPLETED once and then
 * falls back to RESET.
 * @return The value of g_test_sntp_sync_status before the call.
 */
inline sntp_sync_status_t sntp_get_sync_status()
{
    const sntp_sync_status_t status = g_test_sntp_sync_status;
    if (status == SNTP_SYNC_STATUS_COMPLETED)
    {
        g_test_sntp_sync_status = SNTP_SYNC_STATUS_RESET;
    }
    return status;
}

/**
 * Stands in for `sntp_restart()`, which stops and starts a running client.
 * @return false when the client is not running (g_test_sntp_enabled is false), otherwise true.
 */
inline bool sntp_restart()
{
    if (!g_test_sntp_enabled)
    {
        return false;
    }
    ++g_test_sntp_restarts;
    return true;
}

#define esp_sntp_restart sntp_restart
