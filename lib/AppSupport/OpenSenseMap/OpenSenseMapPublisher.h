/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include <ArduinoJson.h>
#include <atomic>
#include "AppConfig/AppConfig.h"
#include "DeviceManager.h"
#include "Publishing/PublisherHealth.h"
#include "Publishing/HttpPublishStatusReader.h"

class WebServer;
class LedController;
class WiFiPortalService;

// Uploads tube rate (CPM) and dose rate (µSv/h) pairs to openSenseMap over
// HTTPS with a pinned root CA. Runs on the main loop task. The HTTP response
// is polled across loop() calls instead of blocking.
class OpenSenseMapPublisher
{
public:
    /**
     * Creates the publisher. No network activity happens until loop().
     *
     * @param config Application configuration; must outlive the publisher.
     *        Read on every loop() so portal changes take effect immediately.
     * @param log Serial/web log sink; must outlive the publisher.
     * @param bridgeVersion Firmware version for the User-Agent header; copied.
     *        May be null (treated as empty).
     * @param health Health record shown in the portal; must outlive the
     *        publisher.
     */
    OpenSenseMapPublisher(AppConfig &config, Print &log, const char *bridgeVersion, PublisherHealth &health);

    /**
     * Initializes the health state. Called once by PeripheralStarter after USB
     * and MQTT start.
     */
    void begin();

    /**
     * Re-syncs the health state with the current configuration. Called from
     * the main loop before every loop(); has no other side effects.
     */
    void updateConfig();

    /**
     * Runs one non-blocking step of the upload state machine on the main loop.
     *
     * Cancels an in-flight request when paused, disabled, or after
     * clearPendingData(); otherwise polls a pending response or starts a new
     * upload. Starting an upload blocks for DNS (at most 15 s), a TCP connect
     * of at most 3 s and a TLS handshake of at most 5 s.
     */
    void loop();

    /**
     * Stores a detector reading for the next upload.
     *
     * A TubeDoseRate reading queues an upload once a TubeRate reading is also
     * present; other command types are ignored, as are empty values and
     * readings while paused. Values are sent as received (text). An active
     * retry back-off stays in effect. Runs on the main loop task and may be
     * called re-entrantly while loop() waits for DNS.
     *
     * @param type Command the value belongs to.
     * @param value Reading as text: CPM for TubeRate, µSv/h for TubeDoseRate.
     */
    void onCommandResult(DeviceManager::CommandType type, const String &value);

    /**
     * Drops queued readings, resets back-off and TLS error state, and asks
     * loop() to abort an in-flight request. Called when the detector
     * disconnects or a detector firmware update starts.
     */
    void clearPendingData();

    /**
     * Pauses or resumes uploads. Pausing closes an open connection at once.
     * The OTA service pauses publishers before a firmware update.
     *
     * @param paused true to stop uploading and ignore new readings.
     */
    void setPaused(bool paused);

    /**
     * Renders the OpenSenseMap settings page (/portal/osem.html).
     *
     * Does nothing if the portal web server is not running. The stored access
     * token is HTML-escaped and inserted into the form.
     *
     * @param portal Portal that owns the web server and configuration.
     * @param message Optional notice shown above the form; HTML-escaped.
     */
    static void SendPortalForm(WiFiPortalService &portal, const String &message = String());

    /**
     * Applies a POST of the OpenSenseMap settings form.
     *
     * Trims the submitted IDs and the access token and, if anything changed,
     * persists the configuration to NVS and logs the changed field names
     * (never their values). Sets or clears the NVS write fault LED code.
     * Called by the portal after its CSRF check.
     *
     * @param server Web server holding the request arguments.
     * @param config Configuration to update in place.
     * @param store NVS store used to persist the configuration.
     * @param led LED controller for the NVS write fault.
     * @param log Log sink for the audit and error messages.
     * @param message Receives the user-facing result text.
     */
    static void HandlePortalPost(WebServer &server,
                                 AppConfig &config,
                                 AppConfigStore &store,
                                 LedController &led,
                                 Print &log,
                                 String &message);

private:
    /**
     * Checks whether uploads are enabled and the box ID and access token are
     * set. Sensor IDs are not checked.
     *
     * @return true if the publisher may upload.
     */
    bool isEnabled() const;

    /**
     * Starts an upload of the queued pair if all preconditions hold.
     *
     * Skips while paused, disabled, offline, within the retry back-off, or
     * less than kMinPublishGapMs after the previous attempt. Otherwise builds
     * the JSON array and calls sendPayload().
     *
     * @return false if nothing is queued; true otherwise, whether or not a
     *         request was started.
     */
    bool publishPending();

    /**
     * Connects to api.opensensemap.org and writes the request (blocking).
     *
     * Validates the server with the pinned ISRG Root X1 CA. On success the
     * response is polled later by pollResponse(). On failure the error is
     * logged and recorded in the health state.
     *
     * @param payload JSON array to send; must stay valid until the call
     *        returns.
     * @return true if the request was written and a response is awaited.
     */
    bool sendPayload(const JsonDocument &payload);

    /**
     * Polls the response status line without blocking and finishes the
     * upload once it is complete, failed, or the 60 s deadline has passed.
     */
    void pollResponse();

    /**
     * Closes the connection and updates queue and back-off state.
     *
     * On success clears the queue unless a newer reading arrived during the
     * request. On failure schedules a retry after
     * OpenSenseMapBackoff::retryDelayMs() plus up to 1 s of random jitter.
     *
     * @param success true if the server answered with a 2xx status.
     */
    void finishUpload(bool success);

    /**
     * Copies the enabled, paused and pending flags into the health record.
     */
    void syncHealthState();

    AppConfig &config_;
    Print &log_;
    String bridgeVersion_;
    PublisherHealth &health_;
    String pendingTubeValue_;
    String pendingDoseValue_;
    bool haveTubeValue_ = false;
    bool haveDoseValue_ = false;
    bool pendingPublish_ = false;
    unsigned long lastAttemptMs_ = 0;
    unsigned long suppressUntilMs_ = 0;
    uint8_t consecutiveFailures_ = 0;
    int lastTlsErrorCode_ = 0;
    String lastTlsErrorText_;
    bool paused_ = false;
    WiFiClientSecure client_;
    HttpPublishResponse::StatusReader responseReader_;
    bool awaitingResponse_ = false;
    std::atomic<bool> cancelResponse_{false};
    uint32_t responseStartedAt_ = 0;
    std::atomic<uint32_t> measurementGeneration_{0};
    uint32_t uploadedGeneration_ = 0;
    JsonDocument payloadDoc_;
};
