/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

// Internal declarations shared by the UsbCdcHost*.cpp files. Not part of the
// public interface: include UsbCdcHost.h from other modules.

#pragma once

#include "UsbCdcHost.h"
#include "usb/vcp.hpp"       // VCP service (C++)
#include "usb/vcp_ch34x.hpp" // CH340/CH341 driver registration
#include "UsbVendorDriverPolicy.h"

namespace UsbCdcHostDetail
{
// Settle time between a successful open and the first bulk OUT transfer. The
// CDC task arms ready_after_tick_ with it; the TX task waits it out.
constexpr TickType_t kTxSettleTicks = pdMS_TO_TICKS(40);

#if __has_include("usb/vcp_ch34x.hpp")
/**
 * VCP driver for WCH CH340/CH341/CH9102 USB-UART bridges.
 *
 * Registered with esp_usb::VCP in UsbCdcHost::begin(). It meets the contract of
 * VCP::register_driver<T>(): a static `vid`, a static `pids` range with
 * constexpr begin()/end(), and a constructor taking (pid, dev_cfg,
 * interface_idx) that throws esp_err_t on failure. VCP::open() catches the
 * error and returns nullptr for ESP_ERR_NOT_FOUND and other codes, but
 * rethrows ESP_ERR_NO_MEM as std::bad_alloc.
 *
 * ch34x_vcp_open() is cdc_acm_host_open() plus vendor handlers for line
 * coding and control lines. The generic CDC-ACM path lacks those handlers.
 */
struct Ch34xVcpDriver : CdcAcmDevice
{
    /**
     * Fixed-size PID table usable as a range in VCP::register_driver<T>().
     */
    struct PidList
    {
        const uint16_t values[5];

        /**
         * @return Pointer to the first PID. Never null.
         */
        constexpr const uint16_t *begin() const
        {
            return values;
        }

        /**
         * @return Pointer one past the last PID.
         */
        constexpr const uint16_t *end() const
        {
            return values + 5;
        }
    };

    static constexpr uint16_t vid = NANJING_QINHENG_MICROE_VID;
    // Defined once in UsbCdcHost.cpp.
    static const PidList pids;

    /**
     * Opens a CH34x device through ch34x_vcp_open(). Called by VCP::open() on
     * the CDC task. Blocks for up to dev_cfg->connection_timeout_ms while the
     * CDC-ACM driver polls for a matching device (0 means wait forever).
     *
     * @param pid Product ID from `pids`.
     * @param dev_cfg Device configuration with callbacks and buffer sizes.
     *        Must not be null. Read during the call; the caller keeps ownership.
     * @param interface_idx USB interface number to claim. Defaults to 0.
     * @throws esp_err_t The error from ch34x_vcp_open(), for example
     *         ESP_ERR_NOT_FOUND when no matching device is attached.
     */
    Ch34xVcpDriver(uint16_t pid, const cdc_acm_host_device_config_t *dev_cfg, uint8_t interface_idx = 0)
    {
        const esp_err_t err = ch34x_vcp_open(pid, interface_idx, dev_cfg, &this->cdc_hdl);
        if (err != ESP_OK)
        {
            throw err;
        }
    }
};
#endif
} // namespace UsbCdcHostDetail
