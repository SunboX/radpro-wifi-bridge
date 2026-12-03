/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <WiFiClientSecure.h>
#include "AppConfig/AppConfig.h"
#include "DeviceInfo/DeviceInfoStore.h"
#include "DeviceManager.h"
#include "OpenRadiation/OpenRadiationMeasurementWindow.h"
#include "Publishing/PublisherHealth.h"

// Submits dose-rate measurements to submit.openradiation.net. Runs on the
// main loop task; an upload blocks the loop until the response status line
// arrives or times out, servicing cooperative work while it waits.
class OpenRadiationPublisher
{
public:
    /**
     * Creates the publisher. No network activity happens until loop().
     *
     * @param config Application configuration; must outlive the publisher.
     * @param deviceInfo Detector info store (device ID, firmware, pulse
     *        count); must outlive the publisher.
     * @param log Serial/web log sink; must outlive the publisher.
     * @param bridgeVersion Firmware version for the User-Agent and
     *        `organisationReporting`; copied. May be null (treated as empty).
     * @param health Health record shown in the portal; must outlive the
     *        publisher.
     */
    OpenRadiationPublisher(AppConfig &config,
                           DeviceInfoStore &deviceInfo,
                           Print &log,
                           const char *bridgeVersion,
                           PublisherHealth &health);

    /**
     * Validates the configuration and initializes the health state. Called
     * once from setup().
     */
    void begin();

    /**
     * Re-checks the required credentials and logs a changed configuration
     * error once. Called from the main loop before every loop().
     */
    void updateConfig();

    /**
     * Uploads the queued measurement when allowed (blocking).
     *
     * An upload blocks for DNS (at most 15 s), the TCP connect (15 s
     * socket timeout), the TLS handshake (framework default, 120 s in
     * Arduino-ESP32 2.x), at most 15 s for the status line and, on failure,
     * up to 1.5 s for the error body. Uploads are spaced at least 60 s
     * apart; failures back off for 120 s.
     */
    void loop();

    /**
     * Stores a detector reading and queues an upload.
     *
     * A non-empty TubeDoseRate reading queues an upload once a TubeRate
     * reading has been seen, cancels any back-off, and starts a new
     * measurement window at the current UTC time with the current pulse
     * count. Other command types and empty values are ignored. Runs on the
     * main loop task and may be called re-entrantly while loop() waits on
     * the network.
     *
     * @param type Command the value belongs to.
     * @param value Reading as text: CPM for TubeRate, µSv/h for TubeDoseRate.
     */
    void onCommandResult(DeviceManager::CommandType type, const String &value);

    /**
     * Drops queued readings, the measurement window and the back-off. Called
     * when the detector disconnects or a detector firmware update starts.
     */
    void clearPendingData();

private:
    /**
     * Checks whether publishing is enabled, an apparatus ID is available and
     * all credentials are set.
     *
     * @return true if the publisher may upload.
     */
    bool isEnabled() const;

    /**
     * Validates the queued reading and uploads it if all preconditions hold.
     *
     * Skips while disabled, offline, within the back-off, or less than 60 s
     * after the previous attempt. Drops a non-positive dose value. Waits
     * 10 s for a valid system time and 120 s when coordinates are missing or
     * the payload cannot be built.
     *
     * @return false if nothing is queued; true otherwise, whether or not an
     *         upload was attempted.
     */
    bool publishPending();

    /**
     * Sends the payload over HTTPS and records the outcome in the health
     * state (blocking; see loop() for the wait limits).
     *
     * @param payload Serialized JSON body containing the API key and user
     *        password; never logged.
     * @return true if the server answered with a 2xx status.
     */
    bool sendPayload(const String &payload);

    /**
     * Builds and serializes the submit payload for the given window.
     *
     * @param outJson Receives the JSON body on success.
     * @param outReportUuid Receives the newly generated report UUID; set even
     *        on failure.
     * @param doseRate Dose rate in µSv/h.
     * @param startTime Window start as ISO 8601 UTC.
     * @param endTime Window end as ISO 8601 UTC.
     * @param startPulseCount Pulse count at the window start, or empty.
     * @param endPulseCount Pulse count at the window end, or empty.
     * @param outError Receives the error message on failure.
     * @return true if the payload was built.
     */
    bool buildPayload(String &outJson,
                      String &outReportUuid,
                      float doseRate,
                      const String &startTime,
                      const String &endTime,
                      const String &startPulseCount,
                      const String &endPulseCount,
                      String &outError);

    /**
     * Formats the current system time as ISO 8601 UTC
     * (`YYYY-MM-DDTHH:MM:SSZ`).
     *
     * @param out Receives the timestamp on success; unchanged on failure.
     * @return false if `time()` is not positive or formatting fails. Note
     *         that an unsynchronized clock still yields a (1970) timestamp.
     */
    bool makeIsoTimestamp(String &out) const;

    /**
     * Resolves the apparatus ID from the configuration or the detector.
     *
     * @return Apparatus ID, or an empty string if neither is known.
     */
    String resolveApparatusId() const;

    /**
     * Reads the rest of an HTTP response for error diagnostics (blocking).
     *
     * Waits at most `timeoutMs`, servicing CooperativePump between polls,
     * and stops early when the server closes the connection.
     *
     * @param client Connected client positioned after the status line.
     * @param timeoutMs Maximum wait in milliseconds.
     * @param maxBytes Bytes kept; further bytes are read and discarded.
     * @return Trimmed response excerpt (headers and body), at most
     *         `maxBytes` long.
     */
    String readResponseBody(WiFiClientSecure &client, unsigned long timeoutMs, size_t maxBytes) const;

    /**
     * Copies the enabled, paused (configuration error), pending and last
     * report UUID state into the health record.
     */
    void syncHealthState();

    /**
     * Generates a random RFC 4122 version 4 UUID with the ESP32 hardware RNG.
     *
     * @return Lowercase UUID string of 36 characters.
     */
    static String generateUuid();

    AppConfig &config_;
    DeviceInfoStore &deviceInfo_;
    Print &log_;
    String bridgeVersion_;
    PublisherHealth &health_;
    String pendingDoseValue_;
    String pendingTubeValue_;
    String lastPublishedReportUuid_;
    String lastConfigError_;
    OpenRadiationMeasurementWindow::MeasurementWindowState measurementWindow_;
    bool haveDoseValue_ = false;
    bool haveTubeValue_ = false;
    bool publishQueued_ = false;
    unsigned long lastAttemptMs_ = 0;
    unsigned long suppressUntilMs_ = 0;
};
