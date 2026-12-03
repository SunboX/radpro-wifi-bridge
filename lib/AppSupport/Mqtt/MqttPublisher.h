/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <array>
#include <functional>
#include "AppConfig/AppConfig.h"
#include "DeviceManager.h"
#include "Mqtt/MqttCommandQueue.h"
#include "Mqtt/MqttDiscoveryState.h"
#include "Mqtt/MqttTransport.h"
#include "Led/LedController.h"

class WebServer;
class WiFiPortalService;

/**
 * Publishes detector readings, Home Assistant discovery and bridge
 * availability to the configured MQTT broker.
 *
 * The implementation is split by responsibility:
 * - `MqttPublisher.cpp`: lifecycle, configuration and command results.
 * - `MqttPublisherConnection.cpp`: broker session and availability (Last Will).
 * - `MqttPublisherTopics.cpp`: topic and slug construction.
 * - `MqttPublisherPublish.cpp`: state publishing and retained republishing.
 * - `MqttPublisherDiscovery.cpp`: Home Assistant discovery payloads.
 * - `MqttPublisherPortal.cpp`: the `/mqtt` configuration portal page.
 *
 * Threading: PubSubClient and all state of this class belong to the Arduino
 * loop task. Only onCommandResult() may be called from another task; it hands
 * results over through a mutex-protected MqttCommandQueue.
 */
class MqttPublisher
{
public:
    /**
     * Creates an idle publisher. Does not touch the network.
     *
     * Derives the bridge ID (`esp32s3-<12 hex digits>`) from the factory MAC
     * in eFuse. The bridge ID names the availability topic and is the topic
     * fallback while no detector ID is known.
     *
     * @param config Application settings. Not owned, must outlive the publisher.
     *        Read on every loop() and updateConfig() call.
     * @param log Log sink for connection and publish messages. Not owned, must
     *        outlive the publisher.
     * @param led LED controller that receives the MQTT fault codes. Not owned,
     *        must outlive the publisher.
     */
    MqttPublisher(AppConfig &config, Print &log, LedController &led);

    /**
     * Configures the MQTT client and applies the current settings.
     *
     * Sets a 1536-byte PubSubClient buffer, the keepalive and the socket
     * timeout from MqttAvailability, then calls updateConfig(). Does not
     * connect. Call once from setup() on the loop task.
     */
    void begin();

    /**
     * Applies changed MQTT settings from the AppConfig.
     *
     * Cheap when nothing changed; the main loop calls it on every iteration.
     * On a change of host, port, credentials, client ID or topic templates it
     * announces `offline` on the old session, stores the new settings, and
     * schedules topic refresh, discovery and a full retained republish. The
     * next loop() reconnects. When MQTT is disabled, the host is empty or the
     * publisher is paused, it disconnects and stays idle; disabling also
     * clears the MQTT LED faults.
     *
     * Loop task only. May block for one MQTT write (at most
     * MqttWrite::deadlineMs) while it announces `offline`.
     */
    void updateConfig();

    /**
     * Runs one MQTT service step on the loop task.
     *
     * Hands up to MqttCommandQueue::kCapacity queued command results to the
     * publishing path, then, if MQTT is enabled and configured: reconnects (at
     * most one attempt per 5000 ms), services PubSubClient keepalive and
     * reads, publishes the next discovery entity (at most one per 1000 ms) and
     * republishes pending retained values (at most one pass per 1000 ms).
     * Records the service time in StallRecorder.
     *
     * A reconnect blocks for DNS (at most 15000 ms in BridgeDnsResolver, which
     * keeps servicing the loop through serviceConnection()), the TCP connect
     * (WiFiClient default of 3000 ms in Arduino-ESP32 2.0.x) and the CONNACK
     * read (bounded by MqttAvailability::kSocketTimeoutSeconds).
     * Each MQTT packet write is bounded by MqttWrite::deadlineMs.
     */
    void loop();

    /**
     * Keeps an existing broker session alive during another component's
     * network wait.
     *
     * Calls only PubSubClient::loop() (keepalive and inbound reads). It never
     * reconnects, drains command results or publishes, so it is safe to call
     * from inside the DNS wait callback and CooperativePump::service() while
     * a publisher is in the middle of an HTTP exchange. Loop task only.
     */
    void serviceConnection();

    /**
     * Queues a detector command result for publishing on the next loop().
     *
     * Thread-safe: called from the DeviceManager result handler, which may run
     * on the USB CDC host task or the loop task. A newer value replaces a queued
     * value of the same type. When MqttCommandQueue::kCapacity different types
     * are already queued, the result is dropped. Blocks only for the queue
     * mutex, which is held for a short copy.
     *
     * @param type Command the value belongs to.
     * @param value Reply value as reported by the detector. Copied.
     */
    void onCommandResult(DeviceManager::CommandType type, const String &value);

    /**
     * Records that the detector was unplugged or its USB connection ended.
     *
     * Handles command results queued before the disconnect first, so a late
     * `deviceId` cannot mark the unplugged detector attached again. Then
     * schedules the retained `(none)` payload on the detector topic, which
     * makes Home Assistant show the detector's entities as unavailable. The
     * next `deviceId` result marks a detector attached again. Loop task only.
     * Publishes the drained results when connected; publishes nothing else.
     */
    void detectorDetached();

    /**
     * Sets the observer that reports the outcome of each publish attempt.
     *
     * The callback runs on the loop task with `true` after a successful
     * publish (also when MQTT is disabled and the value is discarded) and
     * `false` after a failed publish or retained republish. It is not called
     * when a publish is skipped because Wi-Fi is down.
     *
     * @param cb Callback to store. Moved; an empty function disables reporting.
     */
    void setPublishCallback(std::function<void(bool)> cb) { publishCallback_ = std::move(cb); }

    /**
     * Sets the bridge firmware version published as `bridgeVersion` with its
     * own diagnostic discovery entity.
     *
     * Leading and trailing whitespace is removed. An unchanged version is a
     * no-op. A new version is published immediately when connected and
     * schedules its discovery entity again. Loop task only.
     *
     * @param version Firmware version string. An empty string publishes nothing.
     */
    void setBridgeVersion(const String &version);

    /**
     * Pauses or resumes all MQTT activity, for example during an OTA update.
     *
     * While paused, the publisher announces `offline`, disconnects, and
     * discards queued command results instead of publishing them. Loop task
     * only.
     *
     * @param paused true to pause, false to resume on the next loop().
     */
    void pause(bool paused);

    /**
     * Renders the MQTT settings page (`/portal/mqtt.html`) with the current
     * configuration.
     *
     * Runs inside the portal's HTTP handler on the loop task. Does nothing
     * when the portal has no web server. All user-provided values are HTML
     * escaped.
     *
     * @param portal Portal service that owns the web server and template engine.
     * @param message Optional notice shown above the form. Empty hides the notice.
     */
    static void SendPortalForm(WiFiPortalService &portal, const String &message = String());

    /**
     * Validates and stores the MQTT settings posted from the portal form.
     *
     * Trims all text fields. A port outside 1..65535 keeps the stored port. A
     * read interval below kMinReadIntervalMs is raised to that minimum. When a
     * value changed, the whole AppConfig is written to Preferences (NVS) and
     * the change is logged without values. The in-memory config keeps the new
     * values even when the NVS write fails. Sets the NvsWriteFailure LED fault
     * on a failed write and clears it on success. Runs inside the portal's HTTP
     * handler on the loop task; the NVS write blocks for the flash operation.
     *
     * @param server Web server holding the current request arguments.
     * @param config Settings to update in place.
     * @param store Persistent store that receives the updated settings.
     * @param led LED controller for the NvsWriteFailure fault.
     * @param log Log sink for the redacted change log.
     * @param message Receives the user-facing result text.
     * @return true when changed settings were saved, false when nothing changed
     *         or the NVS write failed.
     */
    static bool HandlePortalPost(WebServer &server,
                                 AppConfig &config,
                                 AppConfigStore &store,
                                 LedController &led,
                                 Print &log,
                                 String &message);

private:
    /**
     * Makes sure a broker session exists, connecting if allowed.
     *
     * Consumes a pending MqttTransport write failure first; the failure time
     * then counts as the last attempt, so the reconnect waits 5000 ms. A new
     * attempt needs Wi-Fi and at least 5000 ms since the previous attempt. The
     * connection registers a retained QoS 1 Last Will `offline` on the bridge
     * availability topic and then publishes retained `online` followed by the
     * retained detector topic. On success it
     * schedules discovery and a full retained republish and clears the MQTT
     * LED faults. After a failed connect it clears them and sets the fault
     * that faultCodeForMqttConnectState() derives from the client state.
     *
     * Loop task only. Blocks for DNS (at most 15000 ms), the TCP connect
     * (WiFiClient default of 3000 ms) and the CONNACK read (bounded by
     * MqttAvailability::kSocketTimeoutSeconds).
     *
     * @return true when connected (already or after this attempt), false when
     *         not configured, Wi-Fi is down, the attempt is rate limited, or the
     *         connect or `online` announcement failed.
     */
    bool ensureConnected();

    /**
     * Ends the broker session and leaves the availability topic at `offline`.
     *
     * Publishes retained `offline` and sends a clean DISCONNECT. If that
     * publish fails, it closes the socket without DISCONNECT so the broker
     * publishes the Last Will instead. Does nothing when not connected. Loop
     * task only; blocks for at most one MQTT write (MqttWrite::deadlineMs).
     */
    void disconnectWithAvailability();

    /**
     * Publishes one command result taken from the queue.
     *
     * Model and firmware replies update the discovery device block and
     * schedule discovery again; the locale is only cached. A new detector ID
     * switches all topics to the new slug and schedules discovery and a full
     * retained republish. Power is published as `ON`/`OFF` for `1`/`0`. Random
     * data and data log values are published without the retain flag, all
     * others retained. Ignored while paused or when MQTT is disabled. Loop
     * task only; may connect via publish().
     *
     * @param type Command the value belongs to.
     * @param value Reply value. An empty detector ID is ignored.
     */
    void handleCommandResult(DeviceManager::CommandType type, const String &value);

    /**
     * Rebuilds the topic base and full topic pattern from the templates.
     *
     * Replaces `%deviceid%` and `%DeviceId%` in the topic template with
     * sanitizedDeviceId() through MqttTopic::resolveBase(), strips trailing
     * slashes, and falls back to `radpro/%deviceid%` and `%prefix%/%topic%/`
     * for empty templates. Clears the dirty flag. No I/O.
     */
    void refreshTopics();

    /**
     * Publishes the next pending Home Assistant discovery entity.
     *
     * Publishes the bridge version entity first, then one sensor entity per
     * call with at least 1000 ms between attempts, so discovery never holds
     * the loop for long. Waits until the detector ID is known. Marks discovery
     * complete after the last entity. Loop task only.
     */
    void publishDiscovery();

    /**
     * Publishes one retained Home Assistant discovery config.
     *
     * The config goes to `homeassistant/<component>/<device slug>/<objectId>/config`
     * and references the bridge availability topic. Optional string
     * parameters may be null or empty to omit the field. Uses a shared static
     * JsonDocument, so it is not reentrant. Loop task only. Sets the
     * MqttDiscoveryTooLarge LED fault when the payload does not fit the MQTT
     * buffer and clears it after a successful publish.
     *
     * @param type Command whose state topic the entity reads. Ignored when
     *        leafOverride is set.
     * @param component Home Assistant component, for example `sensor`. Not null.
     * @param objectId Entity object ID within the device. Not null.
     * @param name Entity name. Null or empty uses the device name.
     * @param unit Unit of measurement, or null.
     * @param deviceClass Home Assistant device class, or null.
     * @param stateClass Home Assistant state class, or null.
     * @param payloadOn Binary sensor `on` payload, or null.
     * @param payloadOff Binary sensor `off` payload, or null. Used only together
     *        with payloadOn.
     * @param icon Material Design icon name, or null.
     * @param entityCategory Entity category such as `diagnostic`, or null.
     * @param leafOverride State topic leaf to use instead of the command leaf, or null.
     * @return true when the config was published or the command has no state
     *         topic (nothing to announce), false when it must be retried.
     */
    bool publishDiscoveryEntity(DeviceManager::CommandType type,
                                const char *component,
                                const char *objectId,
                                const char *name,
                                const char *unit,
                                const char *deviceClass,
                                const char *stateClass,
                                const char *payloadOn,
                                const char *payloadOff,
                                const char *icon = nullptr,
                                const char *entityCategory = nullptr,
                                const char *leafOverride = nullptr);

    /**
     * Builds the full state topic for a leaf.
     *
     * Expands `%prefix%` to `stat` and `%topic%` to the topic base in the full
     * topic pattern and appends the leaf after a slash. Uses the cached
     * pattern; callers refresh dirty topics first.
     *
     * @param leaf Topic leaf, for example `tubeRate`.
     * @return Complete topic.
     */
    String buildTopic(const String &leaf) const;

    /**
     * Maps a command to its state topic leaf.
     *
     * @param type Command type.
     * @return Leaf name, or an empty string for commands without a state topic
     *         (model, firmware, locale and unknown types).
     */
    String commandLeaf(DeviceManager::CommandType type) const;

    /**
     * Converts free text into a lowercase MQTT and Home Assistant slug.
     *
     * Keeps letters and digits (lowercased), `-` and `_`. Whitespace, `:`, `.`
     * and `/` become one `-`; other characters are dropped. Trailing `-` are
     * removed.
     *
     * @param raw Text to convert, for example a detector ID or device name.
     * @return The slug, or the bridge ID when nothing remains.
     */
    String makeSlug(const String &raw) const;

    /**
     * Returns the slug that identifies the detector in topics and discovery.
     *
     * @return The detector ID slug, or the bridge ID while no detector ID is known.
     */
    String sanitizedDeviceId() const;

    /**
     * Tells whether telemetry topics are final.
     *
     * publish() and republishRetained() hold readings back while this is
     * false, so they never land under a provisional bridge-ID topic.
     *
     * @return true when the base topic template does not contain the detector
     *         ID, or when the detector has reported its ID.
     */
    bool topicsReady() const;

    /**
     * Publishes a payload to the state topic of a leaf.
     *
     * When MQTT is disabled the payload is discarded and reported as success.
     * Otherwise connects if needed (see ensureConnected()) and publishes with
     * QoS 0. Logs skipped publishes at most once per 5000 ms. Reports the
     * outcome through the publish callback, except when Wi-Fi is down. Loop
     * task only.
     *
     * @param leaf Topic leaf. Empty fails.
     * @param payload Message payload.
     * @param retain Whether the broker retains the message.
     * @return true when published or MQTT is disabled, false otherwise.
     */
    bool publish(const String &leaf, const String &payload, bool retain = true);

    /**
     * Publishes a command value and records it for retained republishing.
     *
     * For retained commands listed in kRetainedTypes_, stores the payload so
     * it is published again after a reconnect or topic change. A failed
     * publish keeps the value pending and allows an immediate republish pass.
     *
     * @param type Command the value belongs to.
     * @param payload Payload to publish.
     * @param retain Whether the broker retains the message.
     * @return true when published, false when the command has no state topic
     *         or the publish failed.
     */
    bool publishCommand(DeviceManager::CommandType type, const String &payload, bool retain = true);

    /**
     * Returns the device name used in discovery.
     *
     * @return The configured device name, else the detector model, else the
     *         detector ID, else MqttDiscoveryDevice::kFallbackName.
     */
    String deviceNameForDiscovery() const;

    /**
     * Returns the device model used in discovery.
     *
     * @return The detector model, or MqttDiscoveryDevice::kFallbackModel
     *         while it is unknown.
     */
    String deviceModelForDiscovery() const;

    /**
     * Sends every discovery message again, starting with the bridge version
     * entity, on the next loop() passes (one message per second).
     *
     * Called whenever a value in the discovery device block or topic changes:
     * detector ID, model, firmware, portal device name, topic settings and a
     * new broker session. No I/O.
     */
    void restartDiscovery();

    /**
     * Marks every known retained value and the bridge version for republishing
     * and allows the next republish pass immediately. No I/O.
     */
    void markAllPending();

    /**
     * Republishes pending retained values to their current topics.
     *
     * Runs at most once per 1000 ms while connected. Stops at the first failed
     * publish, reports it through the publish callback and retries on a later
     * pass. Publishes a pending bridge version afterwards. Loop task only.
     */
    void republishRetained();

    /**
     * Publishes the retained detector topic when it is pending.
     *
     * The payload is the attached detector's slug or `(none)`; see
     * MqttAvailability::detectorPayload(). A failed publish stays pending and
     * is retried at most once per 1000 ms. Loop task only.
     *
     * @return true when published or nothing was pending, false when not
     *         connected or the publish failed.
     */
    bool publishDetectorPresence();

    /**
     * Publishes the discovery entity for the bridge firmware version.
     *
     * @return true when published or no bridge version is known, false when it
     *         must be retried.
     */
    bool publishVersionDiscovery();

    /**
     * Publishes the bridge firmware version as retained `bridgeVersion` when
     * it is pending.
     *
     * @return true when published, nothing was pending or no version is known,
     *         false when the publish failed and stays pending.
     */
    bool publishBridgeVersion();

    /** Last value of one retained command, kept for republishing. */
    struct RetainedState
    {
        DeviceManager::CommandType type; ///< Command this slot belongs to.
        String payload;                  ///< Last published or attempted payload.
        bool hasValue = false;           ///< Whether a payload has been recorded.
        bool pending = false;            ///< Whether the payload still needs publishing.
    };

    /**
     * Finds the retained slot of a command.
     *
     * @param type Command type.
     * @return Pointer into retainedStates_, valid for the publisher's lifetime,
     *         or null when the command is not retained.
     */
    RetainedState *retainedEntry(DeviceManager::CommandType type);

    AppConfig &config_;
    Print &log_;
    MqttTransport wifi_client_;
    PubSubClient mqtt_client_;

    String currentHost_;
    uint16_t currentPort_ = 1883;
    String currentUser_;
    String currentPassword_;
    String clientIdBase_;
    String topicTemplate_;
    String fullTopicTemplate_;
    bool configValid_ = false;
    bool topicDirty_ = true;
    uint32_t lastReconnectAttempt_ = 0;
    unsigned long lastPublishWarning_ = 0;
    String deviceId_;
    String deviceSlug_;
    String bridgeId_;
    String connectedAvailabilityTopic_;
    String topicBase_;
    String fullTopicPattern_;
    std::function<void(bool)> publishCallback_;
    String currentDeviceName_;
    String deviceModel_;
    String deviceFirmware_;
    String deviceLocale_;
    MqttDiscoveryProgress discovery_;
    unsigned long lastDiscoveryAttempt_ = 0;
    unsigned long lastRepublishAttempt_ = 0;
    static const std::array<DeviceManager::CommandType, 15> kRetainedTypes_;
    std::array<RetainedState, kRetainedTypes_.size()> retainedStates_;
    LedController &led_;
    String bridgeVersion_;
    bool bridgeVersionDirty_ = true;
    /// Whether a detector has reported its ID since the last USB disconnect.
    bool detectorAttached_ = false;
    /// Whether the retained detector topic must be published again.
    bool detectorPresenceDirty_ = true;
    /// millis() of the last detector topic publish attempt; 0 means none yet.
    unsigned long lastDetectorPresenceAttempt_ = 0;
    bool paused_ = false;
    MqttCommandQueue pendingCommands_;
};
