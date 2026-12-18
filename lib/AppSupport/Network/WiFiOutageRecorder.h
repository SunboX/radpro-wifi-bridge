/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "Network/WiFiOutageHistory.h"

#include <ArduinoJson.h>
#include <cstdint>

/**
 * Records Wi-Fi station outages for `/bridge.json` and keeps them across restarts in the NVS namespace
 * `bridge-wifi`.
 *
 * disconnected() and recovered() run on the Arduino Wi-Fi event task, reconnectAttempted(), service() and
 * appendJson() on the Arduino loop task. The tracker is guarded by a spinlock; only the loop task writes
 * flash, from service().
 */
namespace WiFiOutageRecorder
{
/**
 * Restores the saved outages. An outage the previous boot left open is closed as Interrupted and saved.
 *
 * Call once from setup() before Wi-Fi starts. Blocks for one NVS read and, when an interrupted outage
 * was found, one NVS write.
 *
 * @param bootId ID of the current boot, stored with new outages.
 * @param interrupted Receives the outage the previous boot left open when the function returns true;
 *        untouched otherwise.
 * @return true when an interrupted outage was found.
 */
bool begin(uint32_t bootId, WiFiOutage::Record &interrupted);

/**
 * Records a station disconnect event. Wi-Fi event task. Does not block.
 *
 * @param reason ESP-IDF `wifi_err_reason_t` value from the disconnect event.
 */
void disconnected(uint8_t reason);

/** Counts a reconnect request issued by the bridge. Loop task. Does not block. */
void reconnectAttempted();

/**
 * Closes the open outage after the station got an IP address. Wi-Fi event task. Does not block.
 *
 * @param closed Receives the closed outage when the function returns true; untouched otherwise.
 * @return true when an outage was open and is now closed.
 */
bool recovered(WiFiOutage::Record &closed);

/**
 * Persists pending changes. Loop task.
 *
 * Writes immediately after an outage opened or closed, and every 300000 ms while an outage is ongoing,
 * with or without new events (bounds flash wear during a long outage; a restart loses at most five minutes
 * of counts and of the recorded length). Retries a failed write after 60000 ms. Blocks for the NVS write
 * when one is due.
 */
void service();

/**
 * Writes `ongoing`, the NVS `storageErrors` count, and the stored `outages` (oldest first) into a JSON
 * object. Loop task.
 *
 * @param target Object to fill.
 */
void appendJson(JsonObject target);
}
