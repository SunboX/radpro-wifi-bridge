/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <WiFiClient.h>
#include <vector>
#include "AppConfig/AppConfig.h"
#include "DeviceManager.h"
#include "Publishing/PublisherHealth.h"

class WebServer;
class LedController;
class WiFiPortalService;

// Uploads CPM, average CPM and dose rate to GMCMap with plain HTTP GET
// requests to www.gmcmap.com:80. Runs on the main loop task; an upload blocks
// the loop until the response status line arrives or times out, servicing
// cooperative work while it waits.
class GmcMapPublisher
{
public:
    /**
     * Creates the publisher. No network activity happens until loop().
     *
     * @param config Application configuration; must outlive the publisher.
     * @param log Serial/web log sink; must outlive the publisher.
     * @param bridgeVersion Firmware version for the User-Agent header; copied.
     *        May be null (treated as empty).
     * @param health Health record shown in the portal; must outlive the
     *        publisher.
     */
    GmcMapPublisher(AppConfig &config, Print &log, const char *bridgeVersion, PublisherHealth &health);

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
     * Uploads the queued reading when allowed (blocking).
     *
     * Does nothing while paused. An upload blocks for DNS (at most 15 s), the
     * TCP connect (10 s socket timeout) and at most 10 s for the status line.
     * Uploads are spaced at least 60 s apart; failures back off for 60 s.
     */
    void loop();

    /**
     * Stores a detector reading and queues an upload.
     *
     * A non-empty TubeRate reading (CPM) is parsed with `toFloat()` and added
     * to the 60 s average window. A non-empty TubeDoseRate reading (µSv/h)
     * queues an upload once a CPM reading exists and cancels any back-off.
     * Other command types and readings while paused are ignored. Runs on the
     * main loop task and may be called re-entrantly while loop() waits on the
     * network.
     *
     * @param type Command the value belongs to.
     * @param value Reading as text.
     */
    void onCommandResult(DeviceManager::CommandType type, const String &value);

    /**
     * Drops queued readings, the average window and the back-off. Called when
     * the detector disconnects or a detector firmware update starts.
     */
    void clearPendingData();

    /**
     * Pauses or resumes uploads. The OTA service pauses publishers before a
     * firmware update. An upload already in progress is not interrupted.
     *
     * @param paused true to stop uploading and ignore new readings.
     */
    void setPaused(bool paused) { paused_ = paused; }

    /**
     * Renders the GMCMap settings page (/portal/gmc.html).
     *
     * Does nothing if the portal web server is not running.
     *
     * @param portal Portal that owns the web server and configuration.
     * @param message Optional notice shown above the form; HTML-escaped.
     */
    static void SendPortalForm(WiFiPortalService &portal, const String &message = String());

    /**
     * Applies a POST of the GMCMap settings form.
     *
     * Trims the account and device IDs and, if anything changed, persists the
     * configuration to NVS and logs the changed field names (never their
     * values). Sets or clears the NVS write fault LED code. Called by the
     * portal after its CSRF check.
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
     * Checks whether uploads are enabled and the account and device IDs are
     * set.
     *
     * @return true if the publisher may upload.
     */
    bool isEnabled() const;

    /**
     * Uploads the queued reading if all preconditions hold.
     *
     * Skips while paused, disabled, offline, within the back-off, or less
     * than 60 s after the previous attempt. Uses the 60 s average as ACPM,
     * or the latest CPM if the window is empty.
     *
     * @return false if nothing is queued; true otherwise, whether or not an
     *         upload was attempted.
     */
    bool publishPending();

    /**
     * Sends one GET request and records the outcome in the health state
     * (blocking; see loop() for the wait limits).
     *
     * @param query Request target from GmcMapPayload::buildLogQuery(); never
     *        logged unredacted.
     * @return true if the server answered with a 2xx status.
     */
    bool sendRequest(const String &query);

    /**
     * Copies the enabled, paused and pending flags into the health record.
     */
    void syncHealthState();

    /**
     * Adds a CPM sample to the average window and drops expired samples.
     *
     * @param cpm Count rate in CPM; non-finite values are ignored.
     * @param now Sample time in milliseconds (`millis()`).
     */
    void addRateSample(float cpm, unsigned long now);

    /**
     * Drops samples older than 60 s. The age `now - timestamp` is computed in
     * unsigned arithmetic, so it stays correct across `millis()` wraparound.
     *
     * @param now Current time in milliseconds (`millis()`).
     */
    void pruneSamples(unsigned long now);

    /**
     * Computes the average CPM over the last 60 s.
     *
     * @param out Receives the average on success; unchanged otherwise.
     * @return false if the window holds no samples.
     */
    bool computeAcpm(float &out);

    AppConfig &config_;
    Print &log_;
    String bridgeVersion_;
    PublisherHealth &health_;
    String pendinguSv_;
    float pendingCpmValue_ = 0.0f;
    bool haveCpm_ = false;
    bool haveuSv_ = false;
    bool publishQueued_ = false;
    unsigned long lastAttemptMs_ = 0;
    unsigned long suppressUntilMs_ = 0;
    bool paused_ = false;
    struct RateSample
    {
        unsigned long timestamp;
        float cpm;
    };
    std::vector<RateSample> rateSamples_;
    float rateSampleSum_ = 0.0f;
};
