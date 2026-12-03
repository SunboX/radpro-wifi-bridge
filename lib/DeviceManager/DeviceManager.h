/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <atomic>
#include <functional>
#include <utility>
#include <vector>
#include "UsbCdcHost.h"

/**
 * Rad Pro command client on top of UsbCdcHost. Keeps an ordered command queue,
 * sends one `GET <name>` request at a time, parses the line-oriented replies
 * (`OK <value>` or `ERROR`, see the Rad Pro communications protocol), retries
 * failed requests and re-synchronizes the reply stream after a timeout.
 *
 * Threading: UsbCdcHost calls the connect/disconnect/line/raw callbacks from
 * its USB CDC tasks, while loop() and the request methods run on the Arduino
 * loop task. All queue and connection state is guarded by an internal FreeRTOS
 * mutex (non-recursive). The line, raw and command result handlers are invoked
 * while that mutex is held, so they must not call back into DeviceManager
 * methods that take it.
 *
 * Only one instance may exist: the static USB callbacks dispatch to the most
 * recently constructed or begun instance.
 *
 * The implementation is split into DeviceManager.cpp (lifecycle, queue, retry)
 * and DeviceManagerReplies.cpp (reply parsing).
 */
class DeviceManager
{
public:
    /** Receives human-readable status lines (no line terminator). */
    using LineHandler = std::function<void(const String &)>;
    /** Receives raw USB receive buffers (data pointer, length in bytes). */
    using RawHandler = std::function<void(const uint8_t *, size_t)>;

    /**
     * Registers this object as the USB callback target and creates the state
     * mutex. Does not touch the USB host; call begin() for that.
     *
     * @param host USB CDC host wrapper; must outlive this object.
     */
    explicit DeviceManager(UsbCdcHost &host);

    /**
     * Convenience overload of begin() for a single VID/PID pair.
     *
     * @param vid USB vendor ID to accept.
     * @param pid USB product ID to accept.
     */
    void begin(uint16_t vid, uint16_t pid);

    /**
     * Installs the USB callbacks and VID/PID filters on the host and resets all
     * command state. Leaves polling disabled; call start() to begin. Called on
     * the Arduino loop task before UsbCdcHost::begin(). Blocks until the state
     * mutex is free.
     *
     * @param vid_pid_allowlist USB (VID, PID) pairs the host should open; copied.
     */
    void begin(const std::vector<std::pair<uint16_t, uint16_t>> &vid_pid_allowlist);

    /**
     * Drives the command queue from the Arduino loop task: clears all pending
     * work when USB is disconnected, issues the next due command, and handles a
     * reply timeout (12000 ms for every command). After a timeout a DeviceId
     * request is retried, any other command starts reply re-synchronization,
     * and the very first DeviceId timeout after attach requests one USB host
     * restart. Non-blocking apart from waiting for the state mutex.
     */
    void loop();

    /** Kind of value a queued command or emitted result carries. */
    enum class CommandType
    {
        DeviceId,
        DeviceModel,
        DeviceFirmware,
        DeviceLocale,
        DevicePower,
        DeviceBatteryVoltage,
        DeviceBatteryPercent,
        DeviceTime,
        DeviceTimeZone,
        DeviceSensitivity,
        TubeDoseRate,
        TubeTime,
        TubePulseCount,
        TubeRate,
        TubeDeadTime,
        TubeDeadTimeCompensation,
        TubeHVFrequency,
        TubeHVDutyCycle,
        RandomData,
        DataLog,
        Generic
    };

    /**
     * Receives every parsed result: (type, value, success). `value` is the
     * trimmed reply payload on success and empty on failure. Derived results
     * (model, firmware, locale, battery percent, dose rate) are emitted with
     * their own type.
     */
    using CommandResultHandler = std::function<void(CommandType, const String &, bool)>;

    /**
     * @param type Command type to name.
     * @return Static enumerator name, or "Unknown" for out-of-range values; never null.
     */
    static const char *commandTypeName(CommandType type);

    /**
     * Lock-free accessor for the stall-capture task.
     *
     * @return Type of the command most recently written to USB.
     */
    CommandType lastQueuedType() const { return last_queued_type_.load(); }

    /**
     * Sets the status line handler. Not synchronized: call during setup,
     * before begin(). Invoked from the USB CDC task and the Arduino loop task.
     *
     * @param handler Handler to store; may be empty to disable status lines.
     */
    void setLineHandler(LineHandler handler) { line_handler_ = std::move(handler); }

    /**
     * Sets the raw receive handler used while raw logging is enabled. Not
     * synchronized: call during setup, before begin(). Invoked from the USB
     * CDC task.
     *
     * @param handler Handler to store; may be empty.
     */
    void setRawHandler(RawHandler handler) { raw_handler_ = std::move(handler); }

    /**
     * Sets the command result handler. Not synchronized: call during setup,
     * before begin(). Invoked with the state mutex held.
     *
     * @param handler Handler to store; may be empty.
     */
    void setCommandResultHandler(CommandResultHandler handler) { command_result_handler_ = std::move(handler); }

    /**
     * Enables or disables forwarding of raw USB receive buffers to the raw
     * handler. Runtime only, not persisted.
     *
     * @param enabled True to forward raw bytes.
     */
    void setRawLogging(bool enabled);

    /** Inverts the raw logging state. Runtime only, not persisted. */
    void toggleRawLogging();

    /**
     * @return True while raw USB bytes are forwarded to the raw handler.
     */
    bool rawLoggingEnabled() const { return raw_logging_enabled_; }

    /**
     * Enables echoing of every received line and queued command to the line
     * handler. Runtime only, not persisted.
     *
     * @param enabled True for verbose logging.
     */
    void setVerboseLogging(bool enabled) { verbose_logging_enabled_ = enabled; }

    /**
     * @return True while verbose line logging is enabled.
     */
    bool verboseLoggingEnabled() const { return verbose_logging_enabled_; }

    /** Enables polling; equivalent to enable(true). */
    void start();

    /** Disables polling and drops all queued commands; equivalent to enable(false). */
    void stop();

    /**
     * Enables or disables the command client. Any state change clears the
     * queue and the identity state; enabling schedules `GET deviceId` after
     * 100 ms. No effect when the state is unchanged. Blocks until the state
     * mutex is free.
     *
     * @param active True to enable, false to disable.
     */
    void enable(bool active);

    /**
     * @return True while the command client is enabled.
     */
    bool enabled() const { return enabled_; }

    /**
     * Queues the periodic telemetry requests (`GET devicePower`,
     * `GET tubePulseCount`, `GET tubeRate`, `GET deviceBatteryVoltage`), each
     * only if it is not already queued or in flight. Ignored until enabled,
     * connected and the detector identity is known. Called on the Arduino loop
     * task once per read interval.
     */
    void requestStats();

    /**
     * Queues `GET randomData` unless it is already pending. Ignored while
     * disabled, disconnected or re-synchronizing replies.
     */
    void requestRandomData();

    /**
     * Queues `GET datalog [args]`. Ignored while disabled, disconnected or
     * re-synchronizing replies. Does not de-duplicate requests.
     *
     * @param args Optional arguments appended after a space; empty for none.
     */
    void requestDataLog(const String &args = String());

    /**
     * Reads the cached sensitivity without taking the state mutex.
     *
     * @return True once a positive tube sensitivity (cpm per µSv/h) was received
     *         on the current connection.
     */
    bool hasSensitivity() const { return device_sensitivity_cpm_per_uSv_ > 0.0f; }

private:

    /** One queued Rad Pro request. */
    struct PendingCommand
    {
        String command;                          ///< Request text without line terminator.
        CommandType type = CommandType::Generic; ///< Expected reply type.
        bool announce = false;                   ///< Echo to the line handler in verbose mode.
        uint8_t retry = 0;                       ///< Retries already scheduled for this request.
        unsigned long ready_ms = 0;              ///< Earliest `millis()` at which it may be sent.
    };

    static DeviceManager *instance_;

    /** UsbCdcHost connect callback (USB CDC task); forwards to onConnected(). */
    static void HandleConnected();
    /** UsbCdcHost disconnect callback (USB CDC event task); forwards to onDisconnected(). */
    static void HandleDisconnected();
    /**
     * UsbCdcHost line callback (USB CDC receive task); forwards to onLine().
     *
     * @param line Received line without terminator (at most 512 bytes plus a
     *             truncation marker).
     */
    static void HandleLine(const String &line);
    /**
     * UsbCdcHost raw receive callback (USB CDC receive task); forwards to onRaw().
     *
     * @param data Received bytes, valid only during the call.
     * @param len  Number of bytes in @p data.
     */
    static void HandleRaw(const uint8_t *data, size_t len);

    /**
     * Resets identity and queue state for a newly opened device, schedules
     * `GET deviceId` after 100 ms when enabled, and reports the VID/PID.
     */
    void onConnected();

    /**
     * Resets identity, queue and sensitivity state after the device was
     * removed and reports the disconnect. Schedules a DeviceId request for the
     * next attach when enabled (dropped again by loop() while disconnected).
     */
    void onDisconnected();

    /**
     * Parses one reply line for the in-flight command. Ignores lines while no
     * command is in flight and the detector keep-alive line. `ERROR` fails the
     * command (except while re-synchronizing). For identity and numeric
     * replies, lines that do not match the expected format are ignored so the
     * command times out instead of accepting a late reply to an earlier
     * request; text-valued types accept any line.
     *
     * @param line Received line without terminator.
     */
    void onLine(const String &line);

    /**
     * Forwards a raw receive buffer to the raw handler while raw logging is on.
     *
     * @param data Received bytes, valid only during the call.
     * @param len  Number of bytes in @p data.
     */
    void onRaw(const uint8_t *data, size_t len);

    /**
     * Queues `GET deviceId`. Caller must hold the state mutex.
     *
     * @param delay_ms Delay before the request may be sent (ms).
     * @param announce True to echo the request in verbose mode.
     */
    void scheduleDeviceId(uint32_t delay_ms, bool announce);

    /**
     * Appends a request to the queue. Caller must hold the state mutex.
     *
     * @param cmd      Request text without line terminator; copied.
     * @param type     Expected reply type.
     * @param delay_ms Delay before the request may be sent (ms).
     * @param announce True to echo the request in verbose mode.
     */
    void enqueueCommand(const String &cmd, CommandType type, uint32_t delay_ms, bool announce);

    /**
     * Caller must hold the state mutex.
     *
     * @param cmd Request text to look for.
     * @return True when @p cmd is the current command or already queued.
     */
    bool isCommandPending(const String &cmd) const;

    /**
     * Issues the current command once due, or picks the first due queued
     * command. While re-synchronizing only DeviceId requests are eligible.
     * Does nothing while a reply is awaited. Caller must hold the state mutex.
     */
    void processQueue();

    /**
     * Writes the current command to USB and starts its reply timeout. If the
     * write fails, keeps the command and retries after 50 ms. Caller must hold
     * the state mutex.
     */
    void issueCurrentCommand();

    /** Completes the current command and issues the next one. Caller must hold the state mutex. */
    void handleSuccess();

    /**
     * Fails the current command and schedules a retry where allowed: up to 4
     * DeviceId retries and 1 retry for telemetry commands, each after 250 ms.
     * Emits a failure result when no retry is scheduled. If USB is already
     * disconnected, drops all queued work without a result. Caller must hold
     * the state mutex.
     */
    void handleError();

    /**
     * Recovers after a non-DeviceId timeout: emits a failure for the expired
     * command, drops the queue and identity state, and waits for a fresh
     * identity reply before any other command is sent. Caller must hold the
     * state mutex.
     */
    void synchronizeReplies();

    /**
     * Invokes the command result handler, if any, with the state mutex held.
     *
     * @param type    Result type.
     * @param value   Parsed payload; empty on failure.
     * @param success True for a parsed reply, false for a failed command.
     */
    void emitResult(CommandType type, const String &value, bool success);

    UsbCdcHost &host_;
    std::atomic<CommandType> last_queued_type_{CommandType::Generic};

    LineHandler line_handler_ = nullptr;
    RawHandler raw_handler_ = nullptr;
    CommandResultHandler command_result_handler_ = nullptr;

    bool raw_logging_enabled_ = false;
    bool verbose_logging_enabled_ = false;
    bool enabled_ = false;
    bool device_id_logged_ = false;
    bool device_details_logged_ = false;
    bool zero_vidpid_recovery_done_ = false; // reserved; currently not used for restart
    bool awaiting_response_ = false;
    bool has_current_command_ = false;
    PendingCommand current_command_{};
    std::vector<PendingCommand> command_queue_;
    SemaphoreHandle_t state_mutex_ = nullptr;
    unsigned long last_request_ms_ = 0;
    float device_sensitivity_cpm_per_uSv_ = 0.0f;
    bool initial_deviceid_recovery_done_ = false;
    bool synchronizing_replies_ = false;
    String known_device_id_;
};
