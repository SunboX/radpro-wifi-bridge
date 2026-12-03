/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>

/** FreeRTOS tick count type (32-bit on the ESP32 port). */
using TickType_t = uint32_t;

/** Block time meaning "wait forever", as in FreeRTOS. */
constexpr TickType_t portMAX_DELAY = 0xffffffffu;
/** FreeRTOS success/true result. */
constexpr int pdTRUE = 1;
/** FreeRTOS failure/false result. */
constexpr int pdFALSE = 0;

/** Stand-in for the ESP-IDF spinlock type; the host shim keeps no lock state. */
using portMUX_TYPE = int;
/** Initializer for an unlocked spinlock. */
constexpr portMUX_TYPE portMUX_INITIALIZER_UNLOCKED = 0;
/**
 * Stands in for the ESP-IDF `portENTER_CRITICAL()` macro. Does nothing, because the host tests run
 * single-threaded; it neither disables interrupts nor detects unbalanced or nested use.
 */
inline void portENTER_CRITICAL(portMUX_TYPE *) {}
/** Stands in for the ESP-IDF `portEXIT_CRITICAL()` macro. Does nothing; see portENTER_CRITICAL(). */
inline void portEXIT_CRITICAL(portMUX_TYPE *) {}
