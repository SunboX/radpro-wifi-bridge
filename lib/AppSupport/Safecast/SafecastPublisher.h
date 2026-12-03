/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include "Safecast/SafecastSampleBuffer.h"
#include <freertos/FreeRTOS.h>

#include "AppConfig/AppConfig.h"
#include "DeviceManager.h"
#include "Publishing/PublisherHealth.h"
#include "Safecast/SafecastConfig.h"

// Uploads detector readings averaged over the configured interval to the
// Safecast API. Runs on the main loop task; an upload blocks the loop until
// the response arrives or times out, servicing cooperative work while it
// waits. The sample buffer is guarded by sampleMux_.
class SafecastPublisher
{
public:
    struct UploadResult
    {
        bool attempted = false;
        bool success = false;
        int statusCode = 0;
        String statusLine;
        String responseBody;
        String errorMessage;
        String redactedUrl;
    };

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
    SafecastPublisher(AppConfig &config, Print &log, const char *bridgeVersion, PublisherHealth &health);

    /**
     * Validates the configuration and sets up sampling. Called once from
     * setup().
     */
    void begin();

    /**
     * Re-validates the configuration, logs a changed configuration error
     * once, and reconfigures the averaging window. Called from the main loop
     * before every loop(); a changed unit or interval clears the history.
     */
    void updateConfig();

    /**
     * Uploads the window average when the interval has elapsed (blocking).
     *
     * Does nothing while paused. An upload blocks for DNS (at most 15 s), the
     * TCP connect (15 s socket timeout), for HTTPS the TLS handshake
     * (framework default, 120 s in Arduino-ESP32 2.x), at most 15 s for the
     * status line, and up to 1.5 s for the response body.
     */
    void loop();

    /**
     * Records a CPM (TubeRate) or µSv/h (TubeDoseRate) reading.
     *
     * Values that are not a complete, finite, non-negative number and other
     * command types are ignored. Runs on the main loop task and may be called
     * re-entrantly while loop() waits on the network.
     *
     * @param type Command the value belongs to.
     * @param value Reading as text.
     */
    void onCommandResult(DeviceManager::CommandType type, const String &value);

    /**
     * Drops all samples and latest readings and clears the retry back-off.
     * Called when the detector disconnects or a detector firmware update
     * starts.
     */
    void clearPendingData();

    /**
     * Pauses or resumes uploads and sample collection. The OTA service pauses
     * publishers before a firmware update.
     *
     * @param paused true to stop uploading and collecting history.
     */
    void setPaused(bool paused);

    /**
     * Returns the sample buffer state for the portal status page.
     *
     * @return Copy taken inside the sample critical section.
     */
    SafecastSampleBuffer::Snapshot sampleSnapshot() const;

    /**
     * Uploads the latest reading once with settings from the portal form
     * (blocking; same limits as loop()).
     *
     * Used by the portal "test upload" action. Does not touch the health
     * counters or the regular upload schedule.
     *
     * @param configOverride Candidate settings to validate and use; the stored
     *        configuration is not changed.
     * @return Outcome with status, response body (at most 512 bytes),
     *         error message, and the URL with the API key redacted.
     */
    UploadResult sendTestUpload(const AppConfig &configOverride);

private:
    /**
     * Checks whether uploads are enabled and the configuration is valid.
     *
     * @return true if the publisher may upload.
     */
    bool isEnabled() const;

    /**
     * Uploads the window average if all preconditions hold.
     *
     * Skips while disabled, offline, within the back-off, or before the
     * upload interval has elapsed since the last attempt. Waits 10 s before
     * retrying when no time or sample is available, and
     * max(interval, 60 s) after a failed upload.
     *
     * @return Always true.
     */
    bool publishPending();

    /**
     * Copies the enabled, paused (OTA or configuration error) and pending
     * (a reading of the selected unit exists) state into the health record.
     */
    void syncHealthState();

    /**
     * Formats the current system time as ISO 8601 UTC
     * (`YYYY-MM-DDTHH:MM:SSZ`) for `captured_at`.
     *
     * @param out Receives the timestamp on success; unchanged on failure.
     * @return false if `time()` is not positive or formatting fails. Note
     *         that an unsynchronized clock still yields a (1970) timestamp.
     */
    bool makeIsoTimestamp(String &out) const;

    /**
     * Applies the enabled state, unit and upload interval to the sample
     * buffer. The averaging window equals the upload interval (saturated at
     * UINT32_MAX ms).
     */
    void configureSampling();

    /**
     * Builds a measurement from the average over the upload interval.
     *
     * @param resolved Validated configuration.
     * @param outMeasurement Receives the measurement on success.
     * @param outError Receives a log message on failure.
     * @return false if no valid time or no sample is available.
     */
    bool buildMeasurementFromAverage(const SafecastConfig::ResolvedConfig &resolved,
                                     SafecastPayload::Measurement &outMeasurement,
                                     String &outError);

    /**
     * Builds a measurement from the latest reading of the configured unit.
     *
     * @param resolved Validated configuration.
     * @param outMeasurement Receives the measurement on success.
     * @param outError Receives a user-facing message on failure.
     * @return false if no valid time or no reading is available.
     */
    bool buildMeasurementFromLatest(const SafecastConfig::ResolvedConfig &resolved,
                                    SafecastPayload::Measurement &outMeasurement,
                                    String &outError);

    /**
     * Serializes a measurement and sends it over HTTP or HTTPS (blocking).
     *
     * Logs the redacted URL and the payload when debug logging is enabled.
     *
     * @param resolved Validated configuration with endpoint and API key.
     * @param measurement Measurement to upload.
     * @param updateHealthState true to record the outcome in the health
     *        state (regular uploads), false for test uploads.
     * @return Upload outcome.
     */
    UploadResult uploadMeasurement(const SafecastConfig::ResolvedConfig &resolved,
                                   const SafecastPayload::Measurement &measurement,
                                   bool updateHealthState);

    /**
     * Connects, writes the POST request and reads the response (blocking).
     *
     * @param client Unconnected WiFiClient or WiFiClientSecure with its
     *        timeouts configured.
     * @param resolved Validated configuration with endpoint and API key.
     * @param payload Serialized JSON body.
     * @param updateHealthState true to record the outcome in the health
     *        state.
     * @return Upload outcome; the response body is capped at 512 bytes.
     */
    template <typename Client>
    UploadResult sendRequest(Client &client,
                             const SafecastConfig::ResolvedConfig &resolved,
                             const String &payload,
                             bool updateHealthState);

    AppConfig &config_;
    Print &log_;
    String bridgeVersion_;
    PublisherHealth &health_;
    String lastConfigError_;
    SafecastSampleBuffer samples_;
    mutable portMUX_TYPE sampleMux_ = portMUX_INITIALIZER_UNLOCKED;
    unsigned long lastAttemptMs_ = 0;
    unsigned long suppressUntilMs_ = 0;
    bool paused_ = false;
};
