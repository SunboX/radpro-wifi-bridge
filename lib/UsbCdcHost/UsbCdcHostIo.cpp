// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// UsbCdcHost data path: the TX queue and its worker task, line coding, and the
// CDC-ACM data and device event callbacks that split received bytes into lines.

#include <cstring>
#include "UsbCdcHostInternal.h"

using namespace esp_usb; // so VCP and CH34x are found
using UsbCdcHostDetail::kTxSettleTicks;

bool UsbCdcHost::enqueueRaw(const uint8_t *data, size_t len, uint32_t timeout_ms)
{
    if (!data || !len || !tx_mutex_)
    {
        return false;
    }

    auto *item = new TxItem();
    if (!item)
    {
        return false;
    }
    item->data = (char *)malloc(len);
    if (!item->data)
    {
        delete item;
        return false;
    }
    memcpy(item->data, data, len);
    item->len = len;
    item->timeout_ms = timeout_ms;

    bool ok = false;
    // A CDC reply callback can enqueue the next command before the same event
    // task delivers the previous OUT completion. Let it return immediately.
    if (xSemaphoreTake(tx_mutex_, 0) == pdTRUE)
    {
        ok = running_ && tx_q_ && !firmware_mode_ && (xQueueSend(tx_q_, &item, 0) == pdTRUE);
        xSemaphoreGive(tx_mutex_);
    }
    if (!ok)
    {
        free(item->data);
        delete item;
        ESP_LOGD(TAG, "enqueueRaw: queue unavailable");
    }
    return ok;
}

bool UsbCdcHost::send(const uint8_t *data, size_t len, uint32_t timeout_ms)
{
    return enqueueRaw(data, len, timeout_ms);
}

bool UsbCdcHost::sendLine(const String &line, uint32_t timeout_ms)
{
    return enqueueRaw(reinterpret_cast<const uint8_t *>(line.c_str()), line.length(), timeout_ms);
}

bool UsbCdcHost::sendCommand(const String &cmd, bool append_crlf, uint32_t timeout_ms)
{
    String out = cmd;
    if (append_crlf)
    {
        out += "\r\n";
    }
    ESP_LOGI(TAG, "Queue cmd: %s", out.c_str());
    return enqueueRaw(reinterpret_cast<const uint8_t *>(out.c_str()), out.length(), timeout_ms);
}

bool UsbCdcHost::setBaud(uint32_t baud)
{
    target_baud_ = baud;
    if (dev_)
    {
        return (configureLineCoding(baud) == ESP_OK);
    }
#if __has_include("usb/vcp.hpp")
    if (vcp_dev_)
    {
        cdc_acm_line_coding_t lc{};
        lc.dwDTERate = baud;
        lc.bCharFormat = 0;
        lc.bParityType = 0;
        lc.bDataBits = 8;
        return (vcp_dev_->line_coding_set(&lc) == ESP_OK);
    }
#endif
    return true;
}

esp_err_t UsbCdcHost::configureLineCoding(uint32_t baud)
{
    if (!dev_)
    {
        return ESP_ERR_INVALID_STATE;
    }

    cdc_acm_line_coding_t lc = {};
    lc.dwDTERate = baud; // use the function argument
    lc.bDataBits = 8;
    lc.bParityType = 0; // none
    lc.bCharFormat = 0; // 1 stop bit

    // When opened via VCP, the underlying handle routes this to vendor requests (CH34x, etc.)
    esp_err_t err = cdc_acm_host_line_coding_set(dev_, &lc);
    if (err == ESP_ERR_NOT_SUPPORTED)
    {
        ESP_LOGW(TAG, "line_coding_set not supported; continuing");
        return ESP_OK;
    }
    if (err != ESP_OK)
    {
        ESP_LOGW(TAG, "line_coding_set failed: %s", esp_err_to_name(err));
        return err;
    }
    ESP_LOGI(TAG, "Line set to %u 8N1", (unsigned)baud);
    return ESP_OK;
}

void UsbCdcHost::TxTaskThunk(void *arg)
{
    static_cast<UsbCdcHost *>(arg)->txTask();
}

UsbCdcHost::TransferProgress UsbCdcHost::transferProgress() const
{
    return {tx_attempts_.load(), tx_completed_.load(), tx_errors_.load(), rx_packets_.load(),
            last_tx_start_ms_.load(), last_tx_end_ms_.load(), last_rx_ms_.load(), last_tx_error_.load()};
}

void UsbCdcHost::txTask()
{
    ESP_LOGI(TAG, "TX task started");
    while (running_)
    {
        TxItem *it = nullptr;
        // 200 ms timeout so the loop notices running_ == false during teardown.
        if (xQueueReceive(tx_q_, &it, pdMS_TO_TICKS(200)) != pdTRUE || !it)
        {
            continue;
        }

        // Wait for device
        while (running_ && !isConnected())
        {
            vTaskDelay(pdMS_TO_TICKS(50));
        }
        if (!running_)
        {
            free(it->data);
            delete it;
            break;
        }

        // Honor settle delay after (re)connect
        const TickType_t readyAt = ready_after_tick_.load();
        TickType_t now = xTaskGetTickCount();
        const TickType_t waitTicks = UsbAttachDelayPolicy::remainingDelay(now, readyAt, kTxSettleTicks);
        if (waitTicks)
        {
            vTaskDelay(waitTicks);
        }

        // Idle flush of unterminated lines after ~100ms of inactivity
        if (!line_buf_.isEmpty() && (now - last_rx_tick_) > pdMS_TO_TICKS(100))
        {
            if (on_line_)
            {
                on_line_(line_buf_);
            }
            line_buf_.clear();
        }

        xSemaphoreTake(tx_mutex_, portMAX_DELAY);
        if (firmware_mode_ || !isConnected())
        {
            xSemaphoreGive(tx_mutex_);
            free(it->data);
            delete it;
            continue;
        }
        ESP_LOGI(TAG, "TX %u bytes (intf=%u)", (unsigned)it->len, (unsigned)opened_intf_idx_);
        last_tx_start_ms_ = millis();
        ++tx_attempts_;
        esp_err_t err = ESP_FAIL;
        if (use_vcp_ && vcp_dev_)
        {
            err = vcp_dev_->tx_blocking(reinterpret_cast<uint8_t *>(it->data), it->len, it->timeout_ms);
        }
        else if (dev_)
        {
            err = cdc_acm_host_data_tx_blocking(dev_, reinterpret_cast<const uint8_t *>(it->data), it->len, it->timeout_ms);
        }
        last_tx_end_ms_ = millis();
        ++tx_completed_;
        xSemaphoreGive(tx_mutex_);
        if (err != ESP_OK)
        {
            last_tx_error_ = err;
            ++tx_errors_;
            ESP_LOGW(TAG, "TX failed: %s", esp_err_to_name(err));
            emitDebugLine(String("USB TX failed: ") + esp_err_to_name(err));
            // A failed transfer may already have reached the detector. The command
            // manager owns timeout and identity synchronization before the next query.
        }
        free(it->data);
        delete it;
    }
    ESP_LOGI(TAG, "TX task exit");
    tx_stopped_ = true;
    vTaskDelete(nullptr);
}

bool UsbCdcHost::DataCb(const uint8_t *data, size_t len, void *user_arg)
{
    auto *self = static_cast<UsbCdcHost *>(user_arg);
    return self ? self->onRx(data, len) : true;
}

void UsbCdcHost::DevEventCb(const cdc_acm_host_dev_event_data_t *event, void *user_arg)
{
    auto *self = static_cast<UsbCdcHost *>(user_arg);
    if (self)
    {
        self->onDevEvent(event);
    }
}

bool UsbCdcHost::onRx(const uint8_t *data, size_t len)
{
    last_rx_ms_ = millis();
    ++rx_packets_;
    if (firmware_mode_)
    {
        // A full queue drops the byte and flags the overflow; firmwareRead()
        // then fails until firmwareDrain() clears the flag.
        for (size_t i = 0; i < len; ++i)
        {
            if (xQueueSend(firmware_rx_, data + i, 0) != pdTRUE)
            {
                firmware_rx_overflow_ = true;
            }
        }
        ++rx_callbacks_returned_;
        return true;
    }
    if (on_raw_)
    {
        on_raw_(data, len); // raw bytes
    }
    last_rx_tick_ = xTaskGetTickCount(); // remember last RX

    for (size_t i = 0; i < len; ++i)
    {
        char c = (char)data[i];
        if (c == '\r' || c == '\n')
        {
            if (!line_buf_.isEmpty())
            {
                if (on_line_)
                {
                    on_line_(line_buf_);
                }
                line_buf_.clear();
            }
        }
        else
        {
            line_buf_ += c;
            // Bound the line buffer: hand over an overlong line marked as truncated.
            if (line_buf_.length() > 512)
            {
                if (on_line_)
                {
                    on_line_(line_buf_ + " …(truncated)");
                }
                line_buf_.clear();
            }
        }
    }
    ++rx_callbacks_returned_;
    return true;
}

void UsbCdcHost::onDevEvent(const cdc_acm_host_dev_event_data_t *event)
{
    switch (event->type)
    {
    case CDC_ACM_HOST_DEVICE_DISCONNECTED:
        connected_ = false;
        ++connection_generation_;
        ESP_LOGI(TAG, "CDC device disconnected");
        // The callback runs on the CDC event task. Defer close so that task
        // can return and drain the canceled transfer callbacks.
        disconnect_pending_ = true;
        connected_vid_ = connected_pid_ = 0;
        adapter_version_ = 0;
        ready_after_tick_ = 0;
        emitDebugLine("USB diag: CDC device disconnected");
        if (on_disconnected_)
        {
            on_disconnected_();
        }
        break;
    case CDC_ACM_HOST_ERROR:
        ESP_LOGE(TAG, "CDC-ACM driver error: %d", event->data.error);
        // Only bulk IN errors stop reception. serviceReceiveRecovery() acts on
        // the pending flag from the Arduino loop, outside this callback.
        if (event->error_source == CDC_ACM_ERROR_BULK_IN_TRANSFER ||
            event->error_source == CDC_ACM_ERROR_BULK_IN_RESUBMIT)
        {
            last_rx_error_ = event->data.error;
            rx_resubmit_failed_ = event->error_source == CDC_ACM_ERROR_BULK_IN_RESUBMIT;
            last_rx_failure_ms_ = millis();
            ++rx_failures_;
            rx_recovery_pending_ = true;
        }
        break;
    case CDC_ACM_HOST_SERIAL_STATE:
        ESP_LOGI(TAG, "Serial state: 0x%04X", event->data.serial_state.val);
        break;
    default:
        ESP_LOGW(TAG, "Unhandled CDC event: %d", event->type);
        break;
    }
}
