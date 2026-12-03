/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "Runtime/StallHistory.h"
#include <ArduinoJson.h>

class UsbCdcHost;
class DeviceManager;

/**
 * Records main-loop stalls and detector silence for `/bridge.json`.
 *
 * The loop task reports its current stage and polling progress. A sampler
 * task checks them once per second and persists incidents to NVS. Progress is
 * protected by a spinlock, the incident history by a mutex. Stage tracking
 * (enter(), restore(), ScopedStage) models one call stack and is meant for the
 * Arduino loop task only.
 */
namespace StallRecorder
{
/**
 * Restores the saved incident history and starts the sampler task.
 *
 * Call once from setup(). Reads the NVS namespace `bridge-stalls`. The task
 * `stall-capture` has a 4096-byte stack and priority 1.
 *
 * @param host USB host queried for transfer counters. Not owned, must outlive
 *        the program.
 * @param device Device manager queried for the last queued command. Not
 *        owned, must outlive the program.
 * @param bootId ID of the current boot, stored with new incidents.
 * @return true when the sampler task started.
 */
bool begin(UsbCdcHost &host, DeviceManager &device, uint32_t bootId);

/** Stage and the millis() time it was entered. */
struct Location { Stage stage; uint32_t since; };

/**
 * Marks the start of a loop stage.
 *
 * @param stage Stage now running.
 * @return The previous stage and its entry time, for restore().
 */
Location enter(Stage stage);

/**
 * Returns to an earlier stage after a nested one.
 *
 * Also updates the longest observed duration when the stage being left is an
 * MQTT transport stage.
 *
 * @param location Value returned by the matching enter().
 */
void restore(Location location);

/** RAII guard that enters a stage and restores the previous one on scope exit. */
class ScopedStage
{
public:
    /**
     * Enters a stage.
     *
     * @param stage Stage that runs for the lifetime of this guard.
     */
    explicit ScopedStage(Stage stage) : previous_(enter(stage)) {}

    /** Restores the stage that was active before construction. */
    ~ScopedStage() { restore(previous_); }
    ScopedStage(const ScopedStage &) = delete;
    ScopedStage &operator=(const ScopedStage &) = delete;
private:
    Location previous_;
};

/**
 * Reports whether detector polling runs. Disabling forgets the last reply,
 * so stall detection re-arms only after the next reply.
 *
 * @param enabled Whether the loop polls the detector.
 * @param intervalMs Poll interval in milliseconds.
 * @param wifiConnected Wi-Fi station state at this loop iteration.
 */
void setPolling(bool enabled, uint32_t intervalMs, bool wifiConnected);

/** Records that a detector poll was queued now. Loop task. */
void requestedPoll();

/**
 * Records a detector telemetry reply now. Arms stall detection while polling
 * is enabled. Called from the command result handler (USB or loop task).
 */
void receivedTelemetry();

/**
 * Counts a Wi-Fi station disconnect. Called from the Wi-Fi event handler.
 *
 * @param reason ESP-IDF `wifi_err_reason_t` value from the disconnect event.
 */
void wifiDisconnected(uint8_t reason);

/**
 * Records the end of an MQTT service call and tracks the longest gap between
 * two calls.
 *
 * @param clientState PubSubClient::state() after the call.
 */
void mqttServiceFinished(int clientState);

/**
 * Counts a failed MQTT packet write.
 *
 * @param elapsedMs Time spent in the failed write in milliseconds.
 * @param error ETIMEDOUT for a missed deadline, otherwise the socket errno.
 */
void mqttWriteFailed(uint32_t elapsedMs, int error);

/**
 * Closes the current incident as a USB watchdog restart and writes it to NVS
 * synchronously. Call on the loop task right before the restart; later
 * samples are ignored. Blocks for the NVS write.
 */
void beforeWatchdogRestart();

/**
 * Writes the live sample, MQTT transport and USB receive counters, and the
 * stored incidents into a JSON object.
 *
 * Called from the HTTP handler on the loop task. May wait for the history
 * mutex while the sampler writes NVS.
 *
 * @param out Object to fill.
 */
void appendJson(JsonObject out);
}
