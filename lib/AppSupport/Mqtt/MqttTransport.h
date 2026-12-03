/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <WiFiClient.h>

/**
 * WiFiClient for PubSubClient with bounded packet writes and stall tracing.
 *
 * Writes never block longer than MqttWrite::deadlineMs. A failed write closes
 * the connection and is kept until MqttPublisher collects it with
 * takeWriteFailure(). Used only on the Arduino loop task.
 */
class MqttTransport : public WiFiClient
{
public:
    using WiFiClient::write;

    /**
     * Writes one MQTT packet without blocking longer than MqttWrite::deadlineMs.
     *
     * Sends with MSG_DONTWAIT and waits 1 ms between would-block retries. On
     * failure it records the failure in StallRecorder, closes the connection
     * and stores the failure for takeWriteFailure().
     *
     * @param data Bytes to send. Not owned.
     * @param size Number of bytes to send.
     * @return size when every byte was sent, 0 when not connected, size is 0,
     *         or the write failed.
     */
    size_t write(const uint8_t *data, size_t size) override;

    /**
     * Reports whether the TCP connection is still open, traced as the
     * StallRecorder MQTT socket status stage.
     *
     * @return Non-zero when connected, as WiFiClient::connected().
     */
    uint8_t connected() override;

    /** Closes the TCP connection, traced as the StallRecorder MQTT socket close stage. */
    void stop() override;

    /** Details of the last failed packet write. */
    struct WriteFailure
    {
        uint32_t at = 0, elapsedMs = 0; ///< millis() when recorded; time spent in the failed write (ms).
        int error = 0;                  ///< ETIMEDOUT, EPIPE or socket errno. 0 means no failure.
    };

    /**
     * Returns and clears the last write failure.
     *
     * @param failure Receives the failure. Unchanged when there is none.
     * @return true when a failure was pending, false otherwise.
     */
    bool takeWriteFailure(WriteFailure &failure);

private:
    WriteFailure failure_;
};
