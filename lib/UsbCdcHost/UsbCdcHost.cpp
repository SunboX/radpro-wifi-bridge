// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// UsbCdcHost lifecycle: construction, configuration setters, USB host install
// and teardown, background restart, and the USB host library daemon task.
// Device attach lives in UsbCdcHostAttach.cpp, data transfer in
// UsbCdcHostIo.cpp, and the firmware updater transport in
// UsbCdcHostFirmware.cpp.

#include "UsbCdcHostInternal.h"

using namespace esp_usb; // so VCP and CH34x are found

#if __has_include("usb/vcp_ch34x.hpp")
using UsbCdcHostDetail::Ch34xVcpDriver;

namespace UsbCdcHostDetail
{
const Ch34xVcpDriver::PidList Ch34xVcpDriver::pids = {{
    CH340_PID,
    CH340_PID_1,
    CH341_PID,
    CH9102F_PID,
    CH9102X_PID}};
} // namespace UsbCdcHostDetail
#endif

UsbCdcHost::UsbCdcHost() : tx_mutex_(xSemaphoreCreateMutex()), descriptor_mutex_(xSemaphoreCreateMutex()) {}

UsbCdcHost::~UsbCdcHost()
{
    stop();
    // A failed teardown leaves the host installed and its tasks may still take
    // the mutex, so leak it rather than delete it under them.
    if (tx_mutex_ && !host_installed_)
    {
        vSemaphoreDelete(tx_mutex_);
    }
    if (descriptor_mutex_ && !host_installed_)
    {
        vSemaphoreDelete(descriptor_mutex_);
    }
}

void UsbCdcHost::setDeviceCallbacks(DeviceCb on_connected, DeviceCb on_disconnected)
{
    on_connected_ = on_connected;
    on_disconnected_ = on_disconnected;
}

void UsbCdcHost::setLineCallback(LineCb on_line)
{
    on_line_ = on_line;
}

void UsbCdcHost::setRawCallback(RawCb cb)
{
    on_raw_ = cb;
}

void UsbCdcHost::setVidPidFilter(uint16_t vid, uint16_t pid)
{
    allowed_devices_.clear();
    if (vid != 0 || pid != 0)
    {
        allowed_devices_.push_back({vid, pid});
    }
}

void UsbCdcHost::setVidPidFilters(const std::vector<std::pair<uint16_t, uint16_t>> &filters)
{
    allowed_devices_.clear();
    for (const auto &entry : filters)
    {
        allowed_devices_.push_back({entry.first, entry.second});
    }
}

void UsbCdcHost::clearVidPidFilters()
{
    allowed_devices_.clear();
}

void UsbCdcHost::addVidPidFilter(uint16_t vid, uint16_t pid)
{
    allowed_devices_.push_back({vid, pid});
}

bool UsbCdcHost::begin()
{
    if (running_)
    {
        return true;
    }
    if (host_installed_)
    {
        stopHost();
        if (host_installed_)
        {
            return false;
        }
    }
    connected_ = false;
    disconnect_pending_ = false;
    rx_recovery_pending_ = false;
    last_err_ = ESP_OK;

#if __has_include("usb/vcp.hpp")
    // VCP::register_driver appends to a static driver list in the VCP service
    // and has no unregister call, so register once per boot.
    static bool vcp_ch34x_registered = false;
    if (!vcp_ch34x_registered)
    {
        esp_usb::VCP::register_driver<Ch34xVcpDriver>();
        vcp_ch34x_registered = true;
    }
#endif

    tx_q_ = xQueueCreate(16, sizeof(TxItem *));
    if (!tx_mutex_)
    {
        tx_mutex_ = xSemaphoreCreateMutex();
    }
    // Optional: without it enumeratedDevice() reports no VID/PID and the open
    // pass falls back to the ID the descriptor client recorded.
    if (!descriptor_mutex_)
    {
        descriptor_mutex_ = xSemaphoreCreateMutex();
    }
    firmware_rx_ = xQueueCreate(1024, sizeof(uint8_t));
    if (!tx_q_ || !tx_mutex_ || !firmware_rx_)
    {
        ESP_LOGE(TAG, "Failed to create TX queue/mutex");
        stopHost();
        return false;
    }

    // Try to install the USB host with level-1 IRQ affinity first; if that IRQ line
    // is already taken (ESP_ERR_NOT_FOUND), fall back to the default allocation.
    usb_host_config_t host_cfg = {}; // Zero selects the defaults: internal PHY, root port powered, standard FIFO split.
    host_cfg.intr_flags = ESP_INTR_FLAG_LEVEL1;
    host_core_ = xPortGetCoreID();
    esp_err_t err = usb_host_install(&host_cfg);
    if (err == ESP_ERR_NOT_FOUND)
    {
        host_cfg.intr_flags = 0; // let esp_intr_alloc choose any low/med level
        err = usb_host_install(&host_cfg);
        if (err == ESP_OK)
        {
            ESP_LOGW(TAG, "usb_host_install fallback succeeded with intr_flags=0");
        }
    }
    last_err_ = err;
    if (err != ESP_OK)
    {
        ESP_LOGE(TAG, "usb_host_install failed: %s", esp_err_to_name(err));
        stopHost();
        return false;
    }

    host_installed_ = true;
    running_ = true;
    daemon_running_ = true;
    /**
     * Starts one worker task with this host as its argument and keeps its
     * stopped flag consistent with the outcome.
     *
     * @param function Task entry point, one of the static *Thunk methods.
     * @param name FreeRTOS task name, must stay valid (a string literal).
     * @param stack Stack depth in bytes (ESP-IDF FreeRTOS counts bytes).
     * @param priority FreeRTOS priority.
     * @param handle Receives the task handle. Must not be null.
     * @param stopped Stopped flag of the worker; cleared before the create
     *        call and set again when the create fails.
     * @return true when xTaskCreatePinnedToCore() returned pdPASS.
     */
    auto startTask = [this](TaskFunction_t function, const char *name, uint32_t stack,
                            UBaseType_t priority, TaskHandle_t *handle, std::atomic<bool> &stopped) {
        stopped = false;
        if (xTaskCreatePinnedToCore(function, name, stack, this, priority, handle, tskNO_AFFINITY) == pdPASS)
        {
            return true;
        }
        stopped = true;
        return false;
    };
    if (!startTask(UsbLibTaskThunk, "usb_lib", 4096, 20, &lib_task_, lib_stopped_))
    {
        last_err_ = ESP_ERR_NO_MEM;
        stopHost();
        return false;
    }
    usb_host_client_config_t cfg = {
        .is_synchronous = false,
        .max_num_event_msg = 16,
        .async = {.client_event_callback = &UsbCdcHost::DbgClientCb, .callback_arg = this}};
    // The descriptor logging client is optional: a failed registration leaves
    // dbg_client_ null and the host runs without it.
    if (usb_host_client_register(&cfg, &dbg_client_) == ESP_OK &&
        !startTask(DbgClientTaskThunk, "usb_dbg", 4096, 19, &dbg_task_, dbg_stopped_))
    {
        last_err_ = ESP_ERR_NO_MEM;
        stopHost();
        return false;
    }
    if (!startTask(CdcTaskThunk, "cdc", 6144, 21, &cdc_task_, cdc_stopped_) ||
        !startTask(TxTaskThunk, "cdc_tx", 4096, 22, &tx_task_, tx_stopped_))
    {
        last_err_ = ESP_ERR_NO_MEM;
        stopHost();
        return false;
    }

    ESP_LOGI(TAG, "USB host + TX queue started");
    return true;
}

bool UsbCdcHost::closeDeviceHandles()
{
    connected_ = false;
    // TX must complete before the driver drains and releases its endpoints.
    if (tx_mutex_ && xSemaphoreTake(tx_mutex_, pdMS_TO_TICKS(3000)) != pdTRUE)
    {
        last_err_ = ESP_ERR_TIMEOUT;
        return false;
    }
    esp_err_t result = ESP_OK;
    if (dev_)
    {
        result = cdc_acm_host_close(dev_);
        if (result == ESP_OK)
        {
            dev_ = nullptr;
        }
    }
#if __has_include("usb/vcp.hpp")
    if (result == ESP_OK && vcp_dev_)
    {
        result = vcp_dev_->close();
        if (result == ESP_OK)
        {
            delete vcp_dev_;
            vcp_dev_ = nullptr;
        }
    }
#endif
    if (result == ESP_OK)
    {
        use_vcp_ = false;
        connected_vid_ = connected_pid_ = 0;
        ready_after_tick_ = 0;
        line_buf_.clear();
        disconnect_pending_ = false;
        rx_recovery_pending_ = false;
    }
    else
    {
        // Keep the handle so the next call retries the close.
        last_err_ = result;
        ESP_LOGW(TAG, "USB close pending: %s", esp_err_to_name(result));
    }
    if (tx_mutex_)
    {
        xSemaphoreGive(tx_mutex_);
    }
    return result == ESP_OK;
}

void UsbCdcHost::stop()
{
    // An OTA stop can arrive while a background USB recovery is finishing.
    while (restart_requested_)
    {
        vTaskDelay(1);
    }
    stopHost();
}

void UsbCdcHost::stopHost()
{
    if (!running_ && !host_installed_ && !tx_q_ && !firmware_rx_)
    {
        return;
    }
    running_ = false;
    const TickType_t started = xTaskGetTickCount();
    /**
     * Tells whether the shared 6 s teardown budget is used up. Uses tick
     * subtraction, so it stays correct across a tick counter wraparound.
     *
     * @return true once 6000 ms have passed since stopHost() started.
     */
    auto expired = [started]() { return xTaskGetTickCount() - started >= pdMS_TO_TICKS(6000); };
    // Let workers release their locks and buffers. Never delete a task in a USB
    // call, and keep the host daemon alive until client cleanup has completed.
    while (!tx_stopped_ || !cdc_stopped_ || !dbg_stopped_)
    {
        if (expired())
        {
            last_err_ = ESP_ERR_TIMEOUT;
            return;
        }
        vTaskDelay(1);
    }
    tx_task_ = cdc_task_ = dbg_task_ = nullptr;
    if (!closeDeviceHandles())
    {
        return;
    }
    if (dbg_client_)
    {
        esp_err_t err = usb_host_client_deregister(dbg_client_);
        if (err != ESP_OK)
        {
            last_err_ = err;
            return;
        }
        dbg_client_ = nullptr;
    }
    if (host_installed_)
    {
        // ESP_ERR_INVALID_STATE also means the CDC-ACM driver was never installed:
        // VCP::open() installs it lazily on the first open attempt. The usb_host_lib_info()
        // loop below still waits for its client to go away.
        esp_err_t err = cdc_acm_host_uninstall();
        if (err != ESP_OK && err != ESP_ERR_INVALID_STATE)
        {
            last_err_ = err;
            return;
        }
        usb_host_lib_info_t info = {};
        for (;;)
        {
            if (lib_stopped_)
            {
                // The daemon is gone, so service the library from here.
                uint32_t flags = 0;
                (void)usb_host_device_free_all();
                (void)usb_host_lib_handle_events(0, &flags);
            }
            err = usb_host_lib_info(&info);
            if (err != ESP_OK)
            {
                last_err_ = err;
                return;
            }
            if (info.num_clients == 0 && info.num_devices == 0)
            {
                break;
            }
            if (expired())
            {
                last_err_ = ESP_ERR_TIMEOUT;
                return;
            }
            vTaskDelay(1);
        }
        daemon_running_ = false;
        while (!lib_stopped_)
        {
            if (expired())
            {
                last_err_ = ESP_ERR_TIMEOUT;
                return;
            }
            vTaskDelay(1);
        }
        lib_task_ = nullptr;
        // Drain a final ALL_FREE notification after the daemon has exited.
        uint32_t flags = 0;
        (void)usb_host_lib_handle_events(0, &flags);
        err = usb_host_uninstall();
        if (err != ESP_OK)
        {
            last_err_ = err;
            return;
        }
        host_installed_ = false;
    }
    // Stable across restarts: queued senders can wake and observe running_ == false.
    if (tx_mutex_)
    {
        xSemaphoreTake(tx_mutex_, portMAX_DELAY);
    }
    if (tx_q_)
    {
        TxItem *item = nullptr;
        while (xQueueReceive(tx_q_, &item, 0) == pdTRUE)
        {
            if (item)
            {
                free(item->data);
                delete item;
            }
        }
        vQueueDelete(tx_q_);
        tx_q_ = nullptr;
    }
    if (firmware_rx_)
    {
        vQueueDelete(firmware_rx_);
        firmware_rx_ = nullptr;
    }
    firmware_mode_ = false;
    if (tx_mutex_)
    {
        xSemaphoreGive(tx_mutex_);
    }
}

void UsbCdcHost::emitDebugLine(const String &line)
{
    if (debug_sink_ && line.length())
    {
        debug_sink_->println(line);
    }
}

bool UsbCdcHost::requestRestart()
{
    if (restart_requested_.exchange(true))
    {
        return true;
    }
    // Pin to host_core_: the USB interrupt was allocated there, and teardown
    // must free it from the same core.
    if (xTaskCreatePinnedToCore(RestartTaskThunk, "usb_restart", 4096, this, 18, nullptr, host_core_) != pdPASS)
    {
        restart_requested_ = false;
        ESP_LOGE(TAG, "Failed to create USB restart task");
        return false;
    }
    return true;
}

UsbCdcHost::ReceiveStatus UsbCdcHost::receiveStatus() const
{
    return {rx_failures_.load(), rx_recoveries_.load(), rx_callbacks_returned_.load(),
            last_rx_failure_ms_.load(), last_rx_error_.load(), rx_resubmit_failed_.load()};
}

void UsbCdcHost::serviceReceiveRecovery(bool detectorReady)
{
    if (!rx_recovery_pending_.exchange(false))
    {
        return;
    }
    const auto failure = receiveStatus();
    emitDebugLine(String("USB bulk IN stopped: ") + (failure.resubmitFailed ? "resubmit error " : "transfer status ") + failure.error);
    // A new or not-yet-identified device already has bounded identity recovery.
    // Never interrupt an update or tear the host down from its own event callback.
    if (!detectorReady || !isConnected() || firmware_mode_ || restart_requested_)
    {
        return;
    }
    if (requestRestart())
    {
        ++rx_recoveries_;
        emitDebugLine("USB bulk IN recovery: restarting USB host.");
    }
}

void UsbCdcHost::RestartTaskThunk(void *arg)
{
    static_cast<UsbCdcHost *>(arg)->restartTask();
}

void UsbCdcHost::restartTask()
{
    ESP_LOGW(TAG, "Restarting USB host by request.");
    stopHost();
    if (!host_installed_)
    {
        vTaskDelay(pdMS_TO_TICKS(50));
        (void)begin();
    }
    if (!running_)
    {
        emitDebugLine(String("USB host restart failed: ") + esp_err_to_name(last_err_));
    }
    restart_requested_ = false;
    vTaskDelete(nullptr);
}

void UsbCdcHost::UsbLibTaskThunk(void *arg)
{
    static_cast<UsbCdcHost *>(arg)->usbLibTask();
}

void UsbCdcHost::usbLibTask()
{
    while (daemon_running_)
    {
        uint32_t flags = 0;
        // 20 ms timeout so the loop notices daemon_running_ == false promptly.
        usb_host_lib_handle_events(pdMS_TO_TICKS(20), &flags);
        if (flags & USB_HOST_LIB_EVENT_FLAGS_NO_CLIENTS)
        {
            usb_host_device_free_all();
        }
    }
    lib_stopped_ = true;
    vTaskDelete(nullptr);
}
