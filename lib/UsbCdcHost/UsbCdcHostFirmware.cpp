// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// UsbCdcHost firmware updater transport: an exclusive, synchronous byte
// channel that bypasses the TX queue and the line splitter while a detector
// firmware update owns the USB link.

#include "UsbCdcHostInternal.h"

using namespace esp_usb; // so VCP and CH34x are found

bool UsbCdcHost::beginFirmwareSession()
{
    if (!isConnected() || !firmware_rx_ || !tx_mutex_ || restart_requested_)
    {
        return false;
    }
    xSemaphoreTake(tx_mutex_, portMAX_DELAY);
    if (firmware_mode_.exchange(true))
    {
        xSemaphoreGive(tx_mutex_);
        return false;
    }
    TxItem *item = nullptr;
    while (xQueueReceive(tx_q_, &item, 0) == pdTRUE)
    {
        free(item->data);
        delete item;
    }
    xSemaphoreGive(tx_mutex_);
    // Let the final telemetry response finish before the first private command.
    delay(300);
    firmwareDrain();
    return isConnected();
}

void UsbCdcHost::endFirmwareSession()
{
    setFirmwareLineCoding(115200, false);
    firmwareDrain();
    firmware_mode_ = false;
}

bool UsbCdcHost::firmwareWrite(const uint8_t *data, size_t len)
{
    if (!firmware_mode_ || !isConnected() || firmware_rx_overflow_)
    {
        return false;
    }
    if (use_vcp_ && vcp_dev_)
    {
        return vcp_dev_->tx_blocking(const_cast<uint8_t *>(data), len, 2000) == ESP_OK;
    }
    return dev_ && cdc_acm_host_data_tx_blocking(dev_, data, len, 2000) == ESP_OK;
}

bool UsbCdcHost::firmwareRead(uint8_t *data, size_t len, uint32_t timeout_ms)
{
    const unsigned long started = millis();
    for (size_t i = 0; i < len; ++i)
    {
        // One budget for the whole read; elapsed time is wraparound-safe.
        const unsigned long elapsed = millis() - started;
        if (!firmware_mode_ || !isConnected() || firmware_rx_overflow_ || elapsed >= timeout_ms ||
            xQueueReceive(firmware_rx_, data + i, pdMS_TO_TICKS(timeout_ms - elapsed)) != pdTRUE)
        {
            return false;
        }
    }
    return true;
}

void UsbCdcHost::firmwareDrain()
{
    uint8_t value;
    if (firmware_rx_)
    {
        while (xQueueReceive(firmware_rx_, &value, 0) == pdTRUE)
        {
            // Discard the stale byte.
        }
    }
    firmware_rx_overflow_ = false;
}

bool UsbCdcHost::setFirmwareLineCoding(uint32_t baud, bool evenParity)
{
    cdc_acm_line_coding_t lc{};
    lc.dwDTERate = baud;
    lc.bDataBits = 8;
    lc.bParityType = evenParity ? 2 : 0; // CDC PSTN line coding: 0 = none, 2 = even
    if (use_vcp_ && vcp_dev_)
    {
        return vcp_dev_->line_coding_set(&lc) == ESP_OK;
    }
    return dev_ && cdc_acm_host_line_coding_set(dev_, &lc) == ESP_OK;
}

bool UsbCdcHost::setFirmwareSignals(bool dtr, bool rts)
{
    if (use_vcp_ && vcp_dev_)
    {
        return vcp_dev_->set_control_line_state(dtr, rts) == ESP_OK;
    }
    return dev_ && cdc_acm_host_set_control_line_state(dev_, dtr, rts) == ESP_OK;
}
