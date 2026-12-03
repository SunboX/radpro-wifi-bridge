/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

/**
 * Keeps the bridge responsive while a publisher waits for the network.
 *
 * Publishers call service() inside their bounded HTTP waits. The firmware
 * registers a callback that services the portal, the detector, the MQTT
 * keepalive and the LED. All functions are for the Arduino loop task; the
 * callback is not synchronized against other tasks.
 */
namespace CooperativePump
{
/** Function run by service(). Must not start another blocking network wait. */
using Callback = void (*)();

/**
 * Registers the callback that service() runs. Call from setup() before any
 * publisher waits.
 *
 * @param callback Function to run, or null to fall back to a plain delay.
 */
void setCallback(Callback callback);

/** Removes the callback; service() then only delays. */
void clearCallback();

/**
 * Runs one cooperative service step during a network wait.
 *
 * Runs the registered callback once. Without a callback it blocks for
 * 10 ms and yields so the idle task can feed its watchdog.
 */
void service();
} // namespace CooperativePump
