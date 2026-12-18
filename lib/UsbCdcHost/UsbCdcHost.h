/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <Arduino.h>
#include <atomic>
#include <utility>
#include <vector>
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_err.h"
#include "esp_intr_alloc.h"
#include "UsbAttachDelayPolicy.h"
#include "UsbDiagnosticMessages.h"

// These headers declare their own C linkage. An extern "C" block around them would
// break the C++ overloads of cdc_acm_host_open().
#include "usb/usb_host.h"
#include "usb/cdc_acm_host.h"
#include "usb/usb_types_stack.h" // usb_device_desc_t

/**
 * USB host wrapper that connects one CDC-ACM or vendor (VCP, CH34x) serial
 * device to the bridge.
 *
 * begin() installs the ESP-IDF USB host library and starts four tasks:
 * - "usb_lib" (usbLibTask): USB host library daemon.
 * - "usb_dbg" (dbgClientTask): descriptor logging client; it records the
 *   VID/PID and attach time of each newly enumerated device.
 * - "cdc" (cdcTask): finds, opens, and closes the device.
 * - "cdc_tx" (txTask): drains the TX queue with blocking bulk OUT transfers.
 * The CDC-ACM driver delivers received data and device events on its own
 * "USB-CDC" task (DataCb, DevEventCb). Application callbacks run there or on
 * the "cdc"/"cdc_tx" tasks, never on the Arduino loop.
 *
 * Implementation files: UsbCdcHost.cpp (lifecycle), UsbCdcHostAttach.cpp
 * (open loop and descriptor client), UsbCdcHostIo.cpp (TX queue, RX line
 * splitting, CDC callbacks), UsbCdcHostFirmware.cpp (updater transport).
 */
class UsbCdcHost
{
public:
    /** Connect or disconnect notification. Takes no arguments. */
    using DeviceCb = void (*)();
    /** Receives one line without its CR/LF terminator. The reference is valid only during the call. */
    using LineCb = void (*)(const String &line);
    /** Receives raw bulk IN bytes. `data` is the driver's buffer and is valid only during the call. */
    using RawCb = void (*)(const uint8_t *data, size_t len);

    /**
     * Creates the TX and descriptor mutexes. Installs nothing; call begin()
     * to start USB. A failed mutex allocation is retried in begin().
     */
    UsbCdcHost();

    /**
     * Stops the host through stop() and deletes the TX and descriptor
     * mutexes. Keeps them when teardown failed and the host is still
     * installed, because worker tasks may still use them. May block like stop().
     */
    ~UsbCdcHost();

    // Lifecycle

    /**
     * Installs the USB host library and starts the worker tasks. Registers the
     * CH34x VCP driver once per boot. The CDC-ACM driver itself is installed
     * lazily by the first VCP::open() in the CDC task.
     *
     * Called from setup/loop through PeripheralStarter and from the restart
     * task. Not thread-safe against a concurrent begin(), stop(), or restart.
     * Returns at once when already running. A leftover installation from a
     * failed teardown is torn down first (stopHost(), up to about 6 s).
     *
     * @return true when the host runs or already ran. false on failure; see
     *         lastError() (for example ESP_ERR_NO_MEM when a task could not be
     *         created, or the usb_host_install() error).
     */
    bool begin();

    /**
     * Waits for a pending background restart to finish, then tears the host
     * down with stopHost(). Called from the OTA update path and the
     * destructor. Must not be called from a UsbCdcHost task or callback.
     *
     * Blocking: the restart wait has no timeout; teardown waits up to about
     * 6 s plus up to 3 s for an in-flight transfer. On failure lastError() is
     * set and the host stays partly installed; begin() retries the teardown.
     */
    void stop();

    // Safe from any task: enqueues TX

    /**
     * Queues a text command for the TX task. Never blocks: returns false when
     * the TX mutex is busy, the queue (16 entries) is full, the host is not
     * running, or a firmware session owns the link. Copies the text to the
     * heap; the caller keeps ownership of `cmd`. Logs the command at info level.
     *
     * @param cmd Command text. An empty command (without CRLF) is rejected.
     * @param append_crlf Appends "\r\n" when true (default).
     * @param timeout_ms Bulk OUT timeout in ms for the eventual transfer,
     *        default 1000. The TX task waits up to this long; queuing does not.
     * @return true when the command was queued. Says nothing about delivery.
     */
    bool sendCommand(const String &cmd, bool append_crlf = true, uint32_t timeout_ms = 1000);

    /**
     * Queues text as is, without a terminator. Same contract as sendCommand().
     *
     * @param line Text to send. Copied; an empty string is rejected.
     * @param timeout_ms Bulk OUT timeout in ms for the transfer, default 1000.
     * @return true when the text was queued.
     */
    bool sendLine(const String &line, uint32_t timeout_ms = 1000);

    /**
     * Queues raw bytes. Same contract as sendCommand().
     *
     * @param data Bytes to send. Copied before return. Null is rejected.
     * @param len Number of bytes, must be greater than 0.
     * @param timeout_ms Bulk OUT timeout in ms for the transfer, default 1000.
     * @return true when the bytes were queued.
     */
    bool send(const uint8_t *data, size_t len, uint32_t timeout_ms = 1000);

    // Line coding (ignored if device doesn’t support it)

    /**
     * Sets the baud rate (8N1) used for the next open and applies it to an
     * open device. Issues a blocking CDC control transfer when a device is
     * open. Not synchronized with the CDC task; call it from the task that
     * owns the host configuration.
     *
     * @param baud Baud rate in bit/s.
     * @return true when no device is open, when the device accepted it, or
     *         when a generic CDC device reports ESP_ERR_NOT_SUPPORTED. false
     *         when the line coding request failed.
     */
    bool setBaud(uint32_t baud);

    // Exclusive, synchronous binary transport for the ROM firmware updater.

    /**
     * Takes the link for a firmware update: drops queued TX commands, makes
     * enqueue calls fail, and routes received bytes to a 1024-byte queue
     * instead of the line callbacks. Called from the "radpro_update" task.
     *
     * Blocking: waits for the TX mutex without a timeout (the holder is
     * bounded by its transfer timeout), then sleeps 300 ms for the last
     * telemetry reply and drains it.
     *
     * @return true when the session started and the device is still
     *         connected. false when not connected, during a restart, or when a
     *         session is already active. A false after the session was
     *         taken (disconnect during the 300 ms) leaves firmware mode on;
     *         RadProUpdateService calls endFirmwareSession() after every
     *         attempt.
     */
    bool beginFirmwareSession();

    /**
     * Ends a firmware session: restores 115200 8N1, drains received bytes,
     * and returns the link to the TX queue and line callbacks. Issues a
     * blocking line coding control transfer.
     */
    void endFirmwareSession();

    /**
     * Writes bytes synchronously during a firmware session, bypassing the TX
     * queue. Blocks up to 2000 ms in the bulk OUT transfer. Not serialized
     * with the TX task, which stays idle while firmware mode is on.
     *
     * @param data Bytes to write. Must not be null when len is non-zero; not
     *        modified and not retained.
     * @param len Number of bytes.
     * @return true when the transfer completed. false outside a session,
     *         after a disconnect, after an RX overflow, or on transfer error.
     */
    bool firmwareWrite(const uint8_t *data, size_t len);

    /**
     * Reads exactly `len` bytes received during a firmware session.
     *
     * @param data Destination buffer of at least `len` bytes. Must not be null
     *        when len is non-zero. Partly filled on failure.
     * @param len Number of bytes to read.
     * @param timeout_ms Total budget in ms for all bytes, not per byte.
     * @return true when all bytes arrived in time. false on timeout, outside
     *         a session, after a disconnect, or after an RX queue overflow.
     */
    bool firmwareRead(uint8_t *data, size_t len, uint32_t timeout_ms);

    /**
     * Discards all bytes in the firmware RX queue and clears the overflow
     * flag. Does not block.
     */
    void firmwareDrain();

    /**
     * Sets the line coding for the firmware updater (8 data bits, 1 stop bit).
     * Blocking CDC or vendor control transfer. Does not check firmware mode.
     *
     * @param baud Baud rate in bit/s.
     * @param evenParity true for even parity, false for none.
     * @return true when the device accepted the setting. false when no device
     *         is open or the request failed (ESP_ERR_NOT_SUPPORTED included).
     */
    bool setFirmwareLineCoding(uint32_t baud, bool evenParity);

    /**
     * Sets the DTR and RTS modem lines, used to select a bootloader or reset
     * the detector. Blocking CDC or vendor control transfer.
     *
     * @param dtr DTR level, true = asserted.
     * @param rts RTS level, true = asserted.
     * @return true when the device accepted the request. false when no device
     *         is open or the request failed.
     */
    bool setFirmwareSignals(bool dtr, bool rts);

    /**
     * Counter that changes on every open and every disconnect. Callers compare
     * two values to detect that the link was replaced. Safe from any task.
     *
     * @return Current generation; wraps around at 2^32.
     */
    uint32_t connectionGeneration() const { return connection_generation_.load(); }

    /**
     * Restarts the USB host in the background on a "usb_restart" task pinned
     * to the core that installed the host. Coalesces requests while one is
     * pending. Does not block. Safe from any task except UsbCdcHost tasks
     * that the restart waits for.
     *
     * @return true when a restart is pending or was started. false when the
     *         task could not be created.
     */
    bool requestRestart();

    /**
     * Reports a bulk IN failure flagged by the CDC event callback and
     * restarts the host when the detector was ready. Called from the Arduino
     * loop (serviceDetector) so the restart never starts inside the CDC
     * callback. Skips the restart during a firmware session or a pending
     * restart. Does not block.
     *
     * @param detectorReady true when the detector was identified and polled;
     *        a device still being identified has its own bounded recovery.
     */
    void serviceReceiveRecovery(bool detectorReady);

    /**
     * Tells the recovery policy that requestRestart() returns before the
     * restart is done.
     *
     * @return Always true.
     */
    bool restartRunsInBackground() const { return true; }

    // App callbacks

    /**
     * Sets the connect and disconnect callbacks. Call before begin(); not
     * synchronized with the tasks that read them. on_connected runs on the
     * "cdc" task after a successful open; on_disconnected runs on the CDC-ACM
     * driver's "USB-CDC" task. Callbacks must not block for long or call
     * stop()/begin().
     *
     * @param on_connected Connect callback. May be null.
     * @param on_disconnected Disconnect callback. May be null.
     */
    void setDeviceCallbacks(DeviceCb on_connected, DeviceCb on_disconnected);

    /**
     * Sets the line callback. Call before begin(). It runs on the "USB-CDC"
     * task for terminated lines and lines over 512 characters (marked
     * " …(truncated)"), and on the "cdc_tx" task for an unterminated line
     * flushed after about 100 ms without RX. Not called in firmware mode.
     *
     * @param on_line Line callback. May be null.
     */
    void setLineCallback(LineCb on_line);

    /**
     * Sets the raw RX callback. Call before begin(). It runs on the "USB-CDC"
     * task for each bulk IN packet before line splitting. Not called in
     * firmware mode.
     *
     * @param cb Raw callback. May be null.
     */
    void setRawCallback(RawCb cb);

    /**
     * Sets the stream that receives USB diagnostic lines. Call before begin().
     * Lines come from several tasks, so the sink must serialize writes itself
     * (DebugLogStream holds a mutex).
     *
     * @param sink Diagnostic stream, not owned; must outlive the host. Null
     *        disables diagnostic lines.
     */
    void setDebugSink(Print *sink) { debug_sink_ = sink; }

    // Optional: restrict to specific VID/PID pairs (empty list = ANY)
    // The CDC task reads the list without locking: change it only while the
    // host is stopped. Allowlisted pairs are tried first; any CDC device is
    // still tried afterwards.

    /**
     * Replaces the allowlist with one pair (legacy single filter).
     *
     * @param vid Vendor ID. When vid and pid are both 0 the list stays empty.
     * @param pid Product ID.
     */
    void setVidPidFilter(uint16_t vid, uint16_t pid);           // legacy single filter

    /**
     * Replaces the allowlist with a copy of `filters`.
     *
     * @param filters VID/PID pairs; an entry of 0 opens any VID or PID.
     *        Copied; the caller keeps ownership.
     */
    void setVidPidFilters(const std::vector<std::pair<uint16_t, uint16_t>> &filters);

    /**
     * Empties the allowlist, so any CDC device is tried.
     */
    void clearVidPidFilters();

    /**
     * Appends one pair to the allowlist without removing duplicates.
     *
     * @param vid Vendor ID, 0 for any.
     * @param pid Product ID, 0 for any.
     */
    void addVidPidFilter(uint16_t vid, uint16_t pid);

    // Status

    /**
     * @return true while the host runs, a device is open, and no disconnect
     *         is waiting to be processed. Safe from any task.
     */
    bool isConnected() const { return running_ && connected_ && !disconnect_pending_; }

    /**
     * @return true once the descriptor client has seen any device since boot,
     *         or while a device is connected. Safe from any task.
     */
    bool hasObservedDevice() const { return observed_device_seq_ != 0 || isConnected(); }

    /**
     * @return millis() timestamp at which the last observed device has
     *         settled (attach time + UsbAttachDelayPolicy::kSettleDelayMs), or
     *         0 when the device is gone or none was seen.
     */
    unsigned long observationReadyAtMs() const { return observed_device_ready_ms_; }

    /**
     * @return Vendor ID of the open device, 0 when none. Taken from the
     *         allowlist entry or the last observed descriptor.
     */
    uint16_t connectedVid() const { return connected_vid_; }

    /**
     * @return Product ID of the open device, 0 when none.
     */
    uint16_t connectedPid() const { return connected_pid_; }

    /**
     * @return Chip version of an open CH34x adapter (vendor request 0x5F, as
     *         the Linux ch341 driver reads it), 0 for other adapters, when the
     *         request failed, or when no device is open. Safe from any task.
     */
    uint8_t adapterVersion() const { return adapter_version_.load(); }

    /**
     * @return Last USB host or CDC error recorded by begin(), teardown, or a
     *         failed close. ESP_OK after a clean begin().
     */
    esp_err_t lastError() const { return last_err_; }

    /** Snapshot of TX/RX counters for stall diagnostics. */
    struct TransferProgress
    {
        uint32_t txAttempts, txCompleted, txErrors, rxPackets; ///< Counters since boot; wrap at 2^32.
        uint32_t lastTxStartMs, lastTxEndMs, lastRxMs;         ///< millis() timestamps, 0 = never.
        int32_t lastTxError;                                    ///< esp_err_t of the last failed transfer.
    };

    /**
     * @return Current TX/RX counters. Each field is read atomically, the set
     *         as a whole is not. Safe from any task.
     */
    TransferProgress transferProgress() const;

    /** Snapshot of bulk IN failures and recoveries. */
    struct ReceiveStatus
    {
        uint32_t failures, recoveries, callbacksReturned, lastFailureMs; ///< Counters since boot; lastFailureMs is a millis() timestamp.
        int error;                                                       ///< USB transfer status of the last failure.
        bool resubmitFailed;                                             ///< true when the transfer could not be resubmitted.
    };

    /**
     * @return Current bulk IN failure counters. Each field is read
     *         atomically, the set as a whole is not. Safe from any task.
     */
    ReceiveStatus receiveStatus() const;

private:
    // Tasks

    /**
     * FreeRTOS entry for the "usb_lib" task.
     *
     * @param arg The UsbCdcHost instance. Must not be null.
     */
    static void UsbLibTaskThunk(void *arg);

    /**
     * FreeRTOS entry for the "cdc" task.
     *
     * @param arg The UsbCdcHost instance. Must not be null.
     */
    static void CdcTaskThunk(void *arg);

    /**
     * FreeRTOS entry for the "cdc_tx" task.
     *
     * @param arg The UsbCdcHost instance. Must not be null.
     */
    static void TxTaskThunk(void *arg);

    /**
     * FreeRTOS entry for the one-shot "usb_restart" task.
     *
     * @param arg The UsbCdcHost instance. Must not be null.
     */
    static void RestartTaskThunk(void *arg);

    /**
     * USB host library daemon. Calls usb_host_lib_handle_events() with a
     * 20 ms timeout and frees all devices once no client is registered.
     * Runs until stopHost() clears daemon_running_, then sets lib_stopped_
     * and deletes itself.
     */
    void usbLibTask();

    /**
     * Open loop. While no device is open it waits for the host to list a
     * device and for the attach settle delay, then tries the allowlist and
     * any device through the VCP drivers and the generic CDC-ACM driver. It
     * closes the handles after a disconnect event. Ends when running_ is
     * cleared: waits (without timeout) for the TX task to stop, closes the
     * device, sets cdc_stopped_, and deletes itself.
     */
    void cdcTask();

    /**
     * TX worker. Takes queued items, waits for a connected device and the
     * post-open settle delay, and sends each item with a blocking bulk OUT
     * transfer bounded by the item's timeout_ms while holding tx_mutex_.
     * Drops items in firmware mode. Also flushes an unterminated RX line after
     * about 100 ms without data. Frees every item it takes. Ends when
     * running_ is cleared, then sets tx_stopped_ and deletes itself.
     */
    void txTask();

    /**
     * Body of the "usb_restart" task: stopHost(), then begin() after 50 ms
     * when the teardown succeeded. Reports a failed restart to the debug
     * sink, clears restart_requested_, and deletes itself. Pinned to
     * host_core_ by requestRestart().
     */
    void restartTask();

    /**
     * Tears down the host: stops the workers, closes the device, deregisters
     * the descriptor client, uninstalls the CDC-ACM driver and USB host
     * library, and frees the TX and firmware queues. Called from begin(),
     * stop(), and the restart task; never from a worker task or USB callback.
     *
     * Blocking: shares one 6000 ms budget across the worker and library
     * waits, plus up to 3000 ms in closeDeviceHandles(), then takes the TX
     * mutex without a timeout. On any failure it records lastError() and
     * returns early, leaving the remaining resources for a later retry.
     */
    void stopHost();

    /**
     * Closes the CDC or VCP device handle and resets the per-connection state.
     * Called from the "cdc" task and stopHost(). Waits up to 3000 ms for the
     * TX mutex so an in-flight transfer completes before the driver releases
     * its endpoints. cdc_acm_host_close() itself waits for in-flight transfers
     * to drain. Clears connected_ in every case.
     *
     * @return true when no handle remains open. false on mutex timeout
     *         (lastError() = ESP_ERR_TIMEOUT) or close failure; the handle is
     *         kept so a later call can retry.
     */
    bool closeDeviceHandles();

    // CDC callbacks

    /**
     * CDC-ACM data callback (cdc_acm_data_callback_t). Runs on the driver's
     * "USB-CDC" task for each completed bulk IN transfer.
     *
     * @param data Received bytes in the driver's buffer, valid only during the call.
     * @param len Number of received bytes.
     * @param user_arg The UsbCdcHost instance; null is tolerated.
     * @return true so the driver reuses the whole IN buffer for the next
     *         transfer (false would ask it to append).
     */
    static bool DataCb(const uint8_t *data, size_t len, void *user_arg);

    /**
     * CDC-ACM device event callback (cdc_acm_host_dev_callback_t). Runs on
     * the driver's "USB-CDC" task.
     *
     * @param event Event data, valid only during the call. Must not be null.
     * @param user_arg The UsbCdcHost instance; null is tolerated.
     */
    static void DevEventCb(const cdc_acm_host_dev_event_data_t *event, void *user_arg);

    /**
     * Handles received bytes on the "USB-CDC" task. In firmware mode it
     * copies them into the firmware queue without blocking and flags an
     * overflow when it is full. Otherwise it calls the raw callback and splits
     * the bytes into lines at CR or LF; empty lines are dropped and lines over
     * 512 characters are passed on early, marked as truncated.
     *
     * @param data Received bytes, valid only during the call.
     * @param len Number of bytes.
     * @return Always true (buffer processed).
     */
    bool onRx(const uint8_t *data, size_t len);

    /**
     * Handles a CDC-ACM device event on the "USB-CDC" task. A disconnect
     * marks the link down and defers the close to the "cdc" task, because
     * cdc_acm_host_close() must not run on the driver task that still has to
     * deliver the canceled transfers. A bulk IN error records the failure and
     * sets rx_recovery_pending_ for serviceReceiveRecovery().
     *
     * @param event Event data, valid only during the call. Must not be null.
     */
    void onDevEvent(const cdc_acm_host_dev_event_data_t *event);

    // Helpers

    /**
     * Sends a CDC SET_LINE_CODING request (8N1) to the generic CDC handle.
     * For a VCP-opened device the handle routes this to the vendor handler.
     * Blocking control transfer.
     *
     * @param baud Baud rate in bit/s.
     * @return ESP_OK on success or when the device reports
     *         ESP_ERR_NOT_SUPPORTED; ESP_ERR_INVALID_STATE when dev_ is null;
     *         otherwise the driver error.
     */
    esp_err_t configureLineCoding(uint32_t baud);

    /**
     * Copies the bytes into a heap TX item and queues it without blocking.
     * Takes tx_mutex_ with a zero timeout: a CDC reply callback can enqueue
     * the next command while the TX task still holds the mutex for the
     * previous transfer. That transfer completes on the same driver task, so
     * waiting there would stall it until the transfer times out.
     *
     * @param data Bytes to send, copied. Null is rejected.
     * @param len Number of bytes, must be greater than 0.
     * @param timeout_ms Bulk OUT timeout in ms stored with the item.
     * @return true when queued; the TX task then owns and frees the item.
     *         false when rejected; nothing is retained.
     */
    bool enqueueRaw(const uint8_t *data, size_t len, uint32_t timeout_ms);

    /**
     * Writes one line to the debug sink when one is set. Empty lines are
     * skipped. Called from every UsbCdcHost task and callback.
     *
     * @param line Text without terminator.
     */
    void emitDebugLine(const String &line);

    /**
     * @param vid Vendor ID to check.
     * @param pid Product ID to check.
     * @return true when the allowlist is empty or holds this exact pair.
     *         Used only for the open failure diagnostic.
     */
    bool matchesAllowlist(uint16_t vid, uint16_t pid) const;
    /**
     * Asks the USB host library whether a device is attached and enumerated
     * and reads the VID/PID from its device descriptor. Called from the CDC
     * task before each open pass.
     *
     * The descriptor is read through the descriptor client, which may open a
     * device only once at a time. descriptor_mutex_ serializes this read with
     * the client's NEW_DEV callback on the "usb_dbg" task.
     *
     * Blocking: waits up to kDescriptorLockTimeoutMs (100 ms) for
     * descriptor_mutex_, then makes three non-blocking USB host library calls.
     *
     * @param vid Receives the enumerated device's vendor ID, or 0 when no
     *        device is listed or its descriptor could not be read.
     * @param pid Receives the product ID, or 0 under the same conditions.
     * @return true when the host lists at least one device, and when the
     *         query itself fails so the open attempt reports the absence.
     */
    bool enumeratedDevice(uint16_t &vid, uint16_t &pid) const;

    static constexpr const char *TAG = "UsbCdcHost";

    TaskHandle_t lib_task_ = nullptr;
    TaskHandle_t cdc_task_ = nullptr;
    TaskHandle_t tx_task_ = nullptr;

    cdc_acm_dev_hdl_t dev_ = nullptr;

    uint32_t target_baud_ = 115200;
    std::atomic<bool> running_{false};
    std::atomic<bool> connected_{false};
    std::atomic<bool> restart_requested_{false};
    std::atomic<bool> disconnect_pending_{false};
    std::atomic<bool> daemon_running_{false};
    std::atomic<bool> lib_stopped_{true}, cdc_stopped_{true}, tx_stopped_{true}, dbg_stopped_{true};
    bool host_installed_ = false;
    BaseType_t host_core_ = 0; // Interrupt allocation and teardown must use the same core.
    uint8_t opened_intf_idx_ = 0xFF; // which CDC interface we opened (for logs)

    // Callbacks
    DeviceCb on_connected_ = nullptr;
    DeviceCb on_disconnected_ = nullptr;
    LineCb on_line_ = nullptr;
    RawCb on_raw_ = nullptr;
    Print *debug_sink_ = nullptr;

    // RX line buffer
    String line_buf_;
    volatile TickType_t last_rx_tick_ = 0;

    // TX queue + mutex
    struct TxItem
    {
        char *data;          // malloc'd copy of the payload, freed by whoever dequeues the item
        size_t len;          // payload length in bytes
        uint32_t timeout_ms; // bulk OUT timeout in ms
    };
    QueueHandle_t tx_q_ = nullptr;
    SemaphoreHandle_t tx_mutex_ = nullptr;
    QueueHandle_t firmware_rx_ = nullptr;
    std::atomic<bool> firmware_mode_{false};
    std::atomic<bool> firmware_rx_overflow_{false};
    std::atomic<uint32_t> connection_generation_{0};
    std::atomic<uint32_t> tx_attempts_{0}, tx_completed_{0}, tx_errors_{0}, rx_packets_{0};
    std::atomic<uint32_t> last_tx_start_ms_{0}, last_tx_end_ms_{0}, last_rx_ms_{0};
    std::atomic<int32_t> last_tx_error_{ESP_OK};
    std::atomic<uint32_t> rx_failures_{0}, rx_recoveries_{0}, rx_callbacks_returned_{0}, last_rx_failure_ms_{0};
    std::atomic<int> last_rx_error_{0};
    std::atomic<bool> rx_recovery_pending_{false}, rx_resubmit_failed_{false};

    struct VidPid
    {
        uint16_t vid;
        uint16_t pid;
    };
    std::vector<VidPid> allowed_devices_;

    uint16_t connected_vid_ = 0;
    uint16_t connected_pid_ = 0;
    // CH34x chip version read on the CDC task at open; cleared on disconnect.
    std::atomic<uint8_t> adapter_version_{0};
    esp_err_t last_err_ = ESP_OK;

    // Post-connect settle time for first TX
    std::atomic<TickType_t> ready_after_tick_{0};

    // VCP wrapper state (when using the VCP service for CH34x/CP210x/FTDI)
    bool use_vcp_ = false;
    CdcAcmDevice *vcp_dev_ = nullptr; // returned by VCP::open(); owned by this host

    // Descriptor logging client
    usb_host_client_handle_t dbg_client_ = nullptr;
    TaskHandle_t dbg_task_ = nullptr;
    volatile uint8_t last_observed_addr_ = 0;
    volatile uint16_t last_observed_vid_ = 0;
    volatile uint16_t last_observed_pid_ = 0;
    volatile uint8_t last_observed_class_ = 0;
    std::atomic<unsigned long> observed_device_ready_ms_{0};
    volatile uint32_t observed_device_seq_ = 0;
    volatile uint32_t reported_open_failure_seq_ = 0;
    // Serializes device open/close on dbg_client_ between the NEW_DEV callback
    // ("usb_dbg" task) and enumeratedDevice() (CDC task). The USB host library
    // rejects a second open of the same device by the same client with
    // ESP_ERR_INVALID_STATE. Created in the constructor, retried in begin().
    SemaphoreHandle_t descriptor_mutex_ = nullptr;
    // Observed device sequence and error of the last vendor open failure that
    // was logged. CDC task only.
    uint32_t vendor_failure_logged_seq_ = 0;
    esp_err_t vendor_failure_logged_err_ = ESP_OK;

    /**
     * FreeRTOS entry for the "usb_dbg" task.
     *
     * @param arg The UsbCdcHost instance. Must not be null.
     */
    static void DbgClientTaskThunk(void *arg);

    /**
     * Event callback of the descriptor logging client. Runs on the "usb_dbg"
     * task inside usb_host_client_handle_events(). On NEW_DEV it opens the
     * device briefly, records VID/PID/class and the settle deadline, bumps
     * observed_device_seq_, and logs the interface and endpoint descriptors.
     * Holds descriptor_mutex_ while the device is open; the CDC task holds it
     * for at most three non-blocking library calls. On DEV_GONE it clears the
     * settle deadline.
     *
     * @param evt Client event, valid only during the call. Null is ignored.
     * @param arg The UsbCdcHost instance. Null is ignored.
     */
    static void DbgClientCb(const usb_host_client_event_msg_t *evt, void *arg);

    /**
     * Body of the "usb_dbg" task: services the descriptor client with a
     * 1000 ms timeout per call while the host runs, then sets dbg_stopped_
     * and deletes itself.
     */
    void dbgClientTask();
};
