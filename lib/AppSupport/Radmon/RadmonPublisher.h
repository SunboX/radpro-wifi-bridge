/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <WiFiClient.h>
#include "AppConfig/AppConfig.h"
#include "DeviceManager.h"
#include "Publishing/PublisherHealth.h"

class WebServer;
class WiFiPortalService;
class LedController;

// Uploads CPM (and dose rate when available) to radmon.org with plain HTTP
// GET requests to port 80. Runs on the main loop task; an upload blocks the
// loop until the response status line arrives or times out, servicing
// cooperative work while it waits.
class RadmonPublisher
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
    RadmonPublisher(AppConfig &config, Print &log, const char *bridgeVersion, PublisherHealth &health);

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
     * Non-empty TubeRate (CPM) and TubeDoseRate (µSv/h) values are stored as
     * text. A dose-rate reading queues an upload once a CPM reading exists
     * and cancels any back-off. Other command types and readings while
     * paused are ignored. Runs on the main loop task and may be called
     * re-entrantly while loop() waits on the network.
     *
     * @param type Command the value belongs to.
     * @param value Reading as text.
     */
    void onCommandResult(DeviceManager::CommandType type, const String &value);

    /**
     * Drops queued readings and the back-off. Called when the detector
     * disconnects or a detector firmware update starts.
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
     * Renders the Radmon settings page (/portal/radmon.html).
     *
     * Does nothing if the portal web server is not running. The stored
     * password is HTML-escaped and inserted into the form.
     *
     * @param portal Portal that owns the web server and configuration.
     * @param message Optional notice shown above the form; HTML-escaped.
     */
    static void SendPortalForm(WiFiPortalService &portal, const String &message = String());

    /**
     * Applies a POST of the Radmon settings form.
     *
     * Trims the user name (the password is stored as entered) and, if
     * anything changed, persists the configuration to NVS and logs the
     * changed field names (never their values). Sets or clears the NVS write
     * fault LED code. Called by the portal after its CSRF check.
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
     * Checks whether uploads are enabled and user and password are set.
     *
     * @return true if the publisher may upload.
     */
    bool isEnabled() const;

    /**
     * Builds the radmon.php submit query and uploads it if all preconditions
     * hold.
     *
     * Skips while paused, disabled, offline, within the back-off, or less
     * than 60 s after the previous attempt. Sends `value`/`unit=CPM` and,
     * when available, `value2`/`unit2=uSv/h`. User and password are
     * URL-encoded; the reading values are inserted as received.
     *
     * @return false if nothing is queued; true otherwise, whether or not an
     *         upload was attempted.
     */
    bool publishPending();

    /**
     * Sends one GET request and records the outcome in the health state
     * (blocking; see loop() for the wait limits).
     *
     * @param query Request target containing the password; never logged
     *        unredacted.
     * @return true if the server answered with a 2xx status.
     */
    bool sendRequest(const String &query);

    /**
     * Copies the enabled, paused and pending flags into the health record.
     */
    void syncHealthState();

    /**
     * Percent-encodes a query parameter value (RFC 3986 unreserved
     * characters are kept).
     *
     * @param input Raw value.
     * @return Encoded value.
     */
    static String urlEncode(const String &input);

    AppConfig &config_;
    Print &log_;
    String bridgeVersion_;
    PublisherHealth &health_;
    String pendingCpm_;
    String pendingUsv_;
    bool haveCpm_ = false;
    bool haveUsv_ = false;
    bool publishQueued_ = false;
    unsigned long lastAttemptMs_ = 0;
    unsigned long suppressUntilMs_ = 0;
    bool paused_ = false;
};
