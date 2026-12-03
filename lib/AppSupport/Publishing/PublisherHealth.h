/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

struct PublisherHealthSnapshot
{
    bool enabled = false;
    bool paused = false;
    bool pending = false;
    uint32_t attempts = 0;
    uint32_t successes = 0;
    uint32_t failures = 0;
    uint32_t consecutiveFailures = 0;
    unsigned long lastAttemptMs = 0;
    unsigned long lastSuccessMs = 0;
    unsigned long lastFailureMs = 0;
    int lastStatusCode = 0;
    String lastStatusLine;
    String lastError;
    String lastResponseTrace;
    String lastReportUuid;
};

// Upload counters and last-result details of one publisher, shown on the
// portal status pages. Written by the owning publisher and read by the portal;
// both run on the main loop task, so no locking is used. Nothing is persisted.
class PublisherHealth
{
public:
    /**
     * Records whether the publisher is enabled and fully configured.
     *
     * @param enabled true if uploads are enabled.
     */
    void setEnabled(bool enabled) { snapshot_.enabled = enabled; }

    /**
     * Records whether uploads are paused (OTA update or configuration error).
     *
     * @param paused true while uploads are paused.
     */
    void setPaused(bool paused) { snapshot_.paused = paused; }

    /**
     * Records whether a measurement is queued for upload.
     *
     * @param pending true while a measurement waits to be sent.
     */
    void setPending(bool pending) { snapshot_.pending = pending; }

    /**
     * Records the report UUID of the last successful upload (OpenRadiation).
     *
     * @param reportUuid UUID string; copied. Empty if none was published yet.
     */
    void setLastReportUuid(const String &reportUuid) { snapshot_.lastReportUuid = reportUuid; }

    /**
     * Counts an upload attempt.
     *
     * @param now Attempt time in milliseconds (`millis()`).
     */
    void noteAttempt(unsigned long now)
    {
        snapshot_.attempts += 1;
        snapshot_.lastAttemptMs = now;
    }

    /**
     * Counts a successful upload and clears the failure streak and last error.
     *
     * @param now Completion time in milliseconds (`millis()`).
     * @param statusCode HTTP status code returned by the service.
     * @param statusLine HTTP status line; copied. Defaults to empty.
     */
    void noteSuccess(unsigned long now,
                     int statusCode,
                     const String &statusLine = String())
    {
        snapshot_.successes += 1;
        snapshot_.consecutiveFailures = 0;
        snapshot_.lastSuccessMs = now;
        snapshot_.lastStatusCode = statusCode;
        snapshot_.lastStatusLine = statusLine;
        snapshot_.lastError = String();
        snapshot_.lastResponseTrace = String();
    }

    /**
     * Counts a failed upload and stores its details.
     *
     * The strings are copied as-is and shown in the portal, so callers must
     * not pass secrets.
     *
     * @param now Failure time in milliseconds (`millis()`).
     * @param error Short error description.
     * @param statusCode HTTP status code, or 0 if no status was received.
     * @param statusLine HTTP status line, if any. Defaults to empty.
     * @param responseTrace Bounded excerpt of the response for diagnostics.
     *        Defaults to empty.
     */
    void noteFailure(unsigned long now,
                     const String &error,
                     int statusCode = 0,
                     const String &statusLine = String(),
                     const String &responseTrace = String())
    {
        snapshot_.failures += 1;
        snapshot_.consecutiveFailures += 1;
        snapshot_.lastFailureMs = now;
        snapshot_.lastStatusCode = statusCode;
        snapshot_.lastStatusLine = statusLine;
        snapshot_.lastError = error;
        snapshot_.lastResponseTrace = responseTrace;
    }

    /**
     * Returns the current health state.
     *
     * @return Reference to the internal snapshot; valid for the lifetime of
     *         this object and changed by later note and set calls.
     */
    const PublisherHealthSnapshot &snapshot() const { return snapshot_; }

private:
    PublisherHealthSnapshot snapshot_;
};
