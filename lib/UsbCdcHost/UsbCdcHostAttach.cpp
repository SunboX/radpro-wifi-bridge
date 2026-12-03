// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// UsbCdcHost device attach: the CDC task that finds and opens a detector
// through a vendor (VCP) driver or the generic CDC-ACM driver, and the
// descriptor logging client that records newly enumerated devices.

#include "UsbCdcHostInternal.h"

using namespace esp_usb; // so VCP and CH34x are found
using UsbCdcHostDetail::kTxSettleTicks;
#if __has_include("usb/vcp_ch34x.hpp")
using UsbCdcHostDetail::Ch34xVcpDriver;
#endif

namespace
{
/**
 * Tells whether a vendor driver registered in begin() claims a device.
 * Pure table lookup; safe from any task. Called from the CDC task.
 *
 * @param vid Vendor ID of the device, 0 when unknown.
 * @param pid Product ID of the device, 0 when unknown.
 * @return true when the device must be opened through its vendor driver.
 */
bool vendorDriverClaims(uint16_t vid, uint16_t pid)
{
#if __has_include("usb/vcp_ch34x.hpp")
    // Keep in step with the VCP::register_driver calls in begin().
    static const UsbVendorDriverPolicy::DriverIds drivers[] = {
        {Ch34xVcpDriver::vid, Ch34xVcpDriver::pids.values,
         sizeof(Ch34xVcpDriver::pids.values) / sizeof(Ch34xVcpDriver::pids.values[0])}};
    return UsbVendorDriverPolicy::claimedByVendorDriver(vid, pid, drivers, sizeof(drivers) / sizeof(drivers[0]));
#else
    (void)vid;
    (void)pid;
    return false;
#endif
}

// How long one open attempt waits for a matching device. cdc_acm_host_open()
// and ch34x_vcp_open() apply it per call; VCP::open() without VID/PID applies
// it to the whole call.
constexpr uint32_t kConnectionTimeoutMs = 150;
// Bulk transfer buffer sizes handed to the CDC-ACM driver, in bytes.
constexpr size_t kOutBufferSize = 512;
constexpr size_t kInBufferSize = 512;
constexpr uint8_t kDefaultInterfaceIndex = 0;
// Interface numbers tried for the data interface, inclusive.
constexpr uint8_t kFirstInterfaceCandidate = 0;
constexpr uint8_t kLastInterfaceCandidate = 2;
} // namespace

void UsbCdcHost::CdcTaskThunk(void *arg)
{
    static_cast<UsbCdcHost *>(arg)->cdcTask();
}

void UsbCdcHost::cdcTask()
{
    ESP_LOGI(TAG, "CDC task started");

    if (!allowed_devices_.empty())
    {
        ESP_LOGI(TAG, "Allowlist contains %u VID/PID pairs", (unsigned)allowed_devices_.size());
        for (const auto &entry : allowed_devices_)
        {
            ESP_LOGI(TAG, "  allow VID=0x%04X PID=0x%04X", entry.vid, entry.pid);
        }
    }
    else
    {
        ESP_LOGI(TAG, "No VID/PID allowlist; will open ANY CDC device");
    }

    // --- Common device config & callback thunk
    cdc_acm_host_device_config_t dev_cfg{};
    dev_cfg.connection_timeout_ms = kConnectionTimeoutMs;
    dev_cfg.out_buffer_size = kOutBufferSize;
    dev_cfg.in_buffer_size = kInBufferSize;
    dev_cfg.event_cb = &UsbCdcHost::DevEventCb;
    dev_cfg.data_cb = &UsbCdcHost::DataCb;
    dev_cfg.user_arg = this;

    while (running_)
    {
        if (disconnect_pending_)
        {
            if (!closeDeviceHandles())
            {
                vTaskDelay(pdMS_TO_TICKS(10));
                continue;
            }
        }
        // If we aren’t open yet, try to find & open a CDC-ACM interface
        if (!dev_ && !vcp_dev_)
        {
            // A detector that enumerates in the middle of a blind pass misses the
            // vendor driver attempt and lands on the generic CDC fallback (issue #27:
            // CH340 on cold boot). ESP-IDF 4.4.7 adds a device to the host's address
            // list only in usbh_hub_enum_done(), so a listed device is fully enumerated
            // and the vendor driver's open finds it on the first try.
            if (!hostHasDevice())
            {
                vTaskDelay(pdMS_TO_TICKS(UsbVendorDriverPolicy::kAttachPollIntervalMs));
                continue;
            }
            const unsigned long readyAtMs = observed_device_ready_ms_.load();
            const uint32_t waitMs = UsbAttachDelayPolicy::remainingDelay(
                millis(), readyAtMs, UsbAttachDelayPolicy::kSettleDelayMs);
            if (waitMs)
            {
                vTaskDelay(pdMS_TO_TICKS(waitMs));
                continue;
            }

            opened_intf_idx_ = kDefaultInterfaceIndex;
            static const uint8_t kIfaceCandidates[] = {kFirstInterfaceCandidate, 1, kLastInterfaceCandidate};

            /**
             * Tries to open one VID/PID pair, first through the registered VCP
             * drivers and then through the generic CDC-ACM driver, over every
             * interface candidate. On success it configures DTR/RTS and 8N1 at
             * target_baud_, arms the TX settle delay, bumps the connection
             * generation, and calls on_connected_ on this CDC task.
             *
             * Blocking: each of up to six open calls (VCP and generic, three
             * interfaces each) polls for about kConnectionTimeoutMs (150 ms,
             * in 50 ms steps) when no matching device answers. VCP::open()
             * with a VID/PID that no registered driver lists returns at once.
             * VCP::open() rethrows ESP_ERR_NO_MEM as std::bad_alloc, which
             * nothing here catches.
             *
             * @param vid Vendor ID to open, 0 for any device.
             * @param pid Product ID to open, 0 for any device.
             * @return true when a device was opened and dev_ or vcp_dev_ is set.
             */
            auto try_open = [&](uint16_t vid, uint16_t pid) -> bool {
                const uint16_t open_vid = vid ? vid : CDC_HOST_ANY_VID;
                const uint16_t open_pid = pid ? pid : CDC_HOST_ANY_PID;
                const uint16_t actual_vid = resolvedVid(vid);
                const uint16_t actual_pid = resolvedPid(pid);

#if __has_include("usb/vcp.hpp")
                // Prefer vendor-specific VCP drivers first
                if (!vcp_dev_)
                {
                    for (uint8_t iface : kIfaceCandidates)
                    {
                        CdcAcmDevice *v = nullptr;
                        opened_intf_idx_ = iface;
                        ESP_LOGD(TAG, "VCP open attempt iface=%u VID=0x%04X PID=0x%04X", iface, open_vid, open_pid);
                        if (vid || pid)
                        {
                            v = esp_usb::VCP::open(open_vid, open_pid, &dev_cfg, opened_intf_idx_);
                        }
                        else
                        {
                            v = esp_usb::VCP::open(&dev_cfg, opened_intf_idx_);
                        }

                        if (v)
                        {
                            vcp_dev_ = v;
                            use_vcp_ = true;
                            connected_vid_ = actual_vid;
                            connected_pid_ = actual_pid;
                            ESP_LOGI(TAG, "CDC/VCP device opened (iface=%u, VID=0x%04X PID=0x%04X)",
                                     opened_intf_idx_, open_vid, open_pid);
                            emitDebugLine(UsbDiagnosticMessages::formatOpenSuccess("VCP",
                                                                                   opened_intf_idx_,
                                                                                   connected_vid_,
                                                                                   connected_pid_));
                            (void)vcp_dev_->set_control_line_state(true, true);
                            cdc_acm_line_coding_t lc{};
                            lc.dwDTERate = target_baud_;
                            lc.bCharFormat = 0;
                            lc.bParityType = 0;
                            lc.bDataBits = 8;
                            (void)vcp_dev_->line_coding_set(&lc);
                            ready_after_tick_ = xTaskGetTickCount() + kTxSettleTicks;
                            ++connection_generation_;
                            connected_ = true;
                            if (on_connected_)
                            {
                                on_connected_();
                            }
                            return true;
                        }
                    }
                }
#endif

                // The generic path repeats the vendor driver's open call without its
                // vendor requests, so a UART bridge would open with no baud rate set.
                // Leave the device closed and let the next pass retry the vendor driver.
                if (vendorDriverClaims(actual_vid, actual_pid))
                {
                    return false;
                }

                for (uint8_t iface : kIfaceCandidates)
                {
                    opened_intf_idx_ = iface;
                    ESP_LOGD(TAG, "CDC host open attempt iface=%u VID=0x%04X PID=0x%04X", iface, open_vid, open_pid);
                    esp_err_t err = cdc_acm_host_open(open_vid, open_pid, opened_intf_idx_, &dev_cfg, &dev_);
                    if (err == ESP_OK && dev_ != nullptr)
                    {
                        use_vcp_ = false;
                        connected_vid_ = actual_vid;
                        connected_pid_ = actual_pid;
                        ESP_LOGI(TAG, "CDC device opened (iface=%u, VID=0x%04X PID=0x%04X)",
                                 opened_intf_idx_, open_vid, open_pid);
                        emitDebugLine(UsbDiagnosticMessages::formatOpenSuccess("CDC",
                                                                               opened_intf_idx_,
                                                                               connected_vid_,
                                                                               connected_pid_));
                        esp_err_t lerr = cdc_acm_host_set_control_line_state(dev_, true, true);
                        if (lerr != ESP_OK && lerr != ESP_ERR_NOT_SUPPORTED)
                        {
                            ESP_LOGW(TAG, "set_control_line_state: %s", esp_err_to_name(lerr));
                        }
                        (void)configureLineCoding(target_baud_);
                        ready_after_tick_ = xTaskGetTickCount() + kTxSettleTicks;
                        ++connection_generation_;
                        connected_ = true;
                        if (on_connected_)
                        {
                            on_connected_();
                        }
                        return true;
                    }
                }
                return false;
            };

            bool opened = false;
            // Always try allowlist first, then ANY immediately to avoid waiting between passes
            if (!allowed_devices_.empty())
            {
                for (const auto &entry : allowed_devices_)
                {
                    ESP_LOGD(TAG, "Trying CDC open for VID=0x%04X PID=0x%04X",
                             entry.vid ? entry.vid : 0,
                             entry.pid ? entry.pid : 0);
                    if (try_open(entry.vid, entry.pid))
                    {
                        opened = true;
                        break;
                    }
                }
            }
            if (!opened)
            {
                if (!allowed_devices_.empty())
                {
                    ESP_LOGW(TAG, "Allowlist attempts failed; trying ANY CDC device");
                }
                opened = try_open(0, 0);
            }

            if (!opened)
            {
                // Report each observed device once, not on every retry pass.
                const uint32_t observedSeq = observed_device_seq_;
                if (observedSeq != 0 && observedSeq != reported_open_failure_seq_)
                {
                    reported_open_failure_seq_ = observedSeq;
                    emitDebugLine(UsbDiagnosticMessages::formatOpenFailureSummary(last_observed_vid_,
                                                                                  last_observed_pid_,
                                                                                  last_observed_class_,
                                                                                  matchesAllowlist(last_observed_vid_, last_observed_pid_),
                                                                                  kFirstInterfaceCandidate,
                                                                                  kLastInterfaceCandidate));
                }
                // Nothing opened yet; avoid tight loop
                vTaskDelay(pdMS_TO_TICKS(75));
                continue;
            }
            continue;
        }
        else
        {

            // Already open; keep the task responsive but light
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }

    while (!tx_stopped_)
    {
        vTaskDelay(1);
    }
    (void)closeDeviceHandles();
    ESP_LOGI(TAG, "CDC task stopped");
    cdc_stopped_ = true;
    vTaskDelete(nullptr);
}

bool UsbCdcHost::matchesAllowlist(uint16_t vid, uint16_t pid) const
{
    if (allowed_devices_.empty())
    {
        return true;
    }

    for (const auto &entry : allowed_devices_)
    {
        if (entry.vid == vid && entry.pid == pid)
        {
            return true;
        }
    }
    return false;
}

bool UsbCdcHost::hostHasDevice() const
{
    uint8_t address = 0;
    int count = 0;
    // Only presence matters: usb_host_device_addr_list_fill() (ESP-IDF 4.4) fills
    // at most list_len addresses and returns that count, so count is 0 or 1.
    const bool ok = usb_host_device_addr_list_fill(sizeof(address), &address, &count) == ESP_OK;
    return UsbVendorDriverPolicy::shouldStartOpenPass(ok, count);
}

uint16_t UsbCdcHost::resolvedVid(uint16_t requestedVid) const
{
    if (requestedVid)
    {
        return requestedVid;
    }
    if (last_observed_vid_)
    {
        return last_observed_vid_;
    }
    return connected_vid_;
}

uint16_t UsbCdcHost::resolvedPid(uint16_t requestedPid) const
{
    if (requestedPid)
    {
        return requestedPid;
    }
    if (last_observed_pid_)
    {
        return last_observed_pid_;
    }
    return connected_pid_;
}

void UsbCdcHost::DbgClientTaskThunk(void *arg)
{
    static_cast<UsbCdcHost *>(arg)->dbgClientTask();
}

void UsbCdcHost::dbgClientTask()
{
    ESP_LOGI(TAG, "DBG client task started");
    while (running_ && dbg_client_)
    {
        // 1 s timeout so the loop notices running_ == false during teardown.
        esp_err_t err = usb_host_client_handle_events(dbg_client_, pdMS_TO_TICKS(1000));
        if (err != ESP_OK && err != ESP_ERR_TIMEOUT)
        {
            ESP_LOGW(TAG, "dbg handle_events: %s", esp_err_to_name(err));
        }
    }
    dbg_stopped_ = true;
    vTaskDelete(nullptr);
}

void UsbCdcHost::DbgClientCb(const usb_host_client_event_msg_t *evt, void *arg)
{
    auto *self = static_cast<UsbCdcHost *>(arg);
    if (!self || !evt)
    {
        return;
    }

    switch (evt->event)
    {
    case USB_HOST_CLIENT_EVENT_NEW_DEV:
    {
        usb_device_handle_t devH = nullptr;
        if (usb_host_device_open(self->dbg_client_, evt->new_dev.address, &devH) == ESP_OK)
        {
            const usb_device_desc_t *dd = nullptr;
            if (usb_host_get_device_descriptor(devH, &dd) == ESP_OK && dd)
            {
                self->last_observed_addr_ = evt->new_dev.address;
                self->last_observed_vid_ = dd->idVendor;
                self->last_observed_pid_ = dd->idProduct;
                self->last_observed_class_ = dd->bDeviceClass;
                self->observed_device_ready_ms_ = UsbAttachDelayPolicy::readyAt(millis());
                self->observed_device_seq_ += 1;
                ESP_LOGI(TAG, "NEW DEV addr=%u VID=0x%04X PID=0x%04X class=0x%02X",
                         evt->new_dev.address, dd->idVendor, dd->idProduct, dd->bDeviceClass);
                self->emitDebugLine(UsbDiagnosticMessages::formatObservedDevice(evt->new_dev.address,
                                                                                 dd->idVendor,
                                                                                 dd->idProduct,
                                                                                 dd->bDeviceClass));
            }
            const usb_config_desc_t *cfg = nullptr;
            if (usb_host_get_active_config_descriptor(devH, &cfg) == ESP_OK && cfg)
            {
                // Walk the descriptors by their bLength. Stop at a zero length or a
                // descriptor that would run past wTotalLength.
                const uint8_t *p = (const uint8_t *)cfg;
                const uint8_t *end = p + cfg->wTotalLength;
                while (p + 2 <= end)
                {
                    uint8_t len = p[0], type = p[1];
                    if (!len || p + len > end)
                    {
                        break;
                    }
                    if (type == USB_B_DESCRIPTOR_TYPE_INTERFACE && len >= sizeof(usb_intf_desc_t))
                    {
                        auto *ifd = (const usb_intf_desc_t *)p;
                        ESP_LOGI(TAG, "  IF#%u class=0x%02X sub=0x%02X proto=0x%02X",
                                 ifd->bInterfaceNumber, ifd->bInterfaceClass, ifd->bInterfaceSubClass, ifd->bInterfaceProtocol);
                        self->emitDebugLine(UsbDiagnosticMessages::formatInterfaceDescriptor(ifd->bInterfaceNumber,
                                                                                              ifd->bInterfaceClass,
                                                                                              ifd->bInterfaceSubClass,
                                                                                              ifd->bInterfaceProtocol));
                    }
                    else if (type == USB_B_DESCRIPTOR_TYPE_ENDPOINT && len >= sizeof(usb_ep_desc_t))
                    {
                        auto *ep = (const usb_ep_desc_t *)p;
                        ESP_LOGI(TAG, "    EP addr=0x%02X attr=0x%02X maxPkt=%u interval=%u",
                                 ep->bEndpointAddress, ep->bmAttributes, ep->wMaxPacketSize, ep->bInterval);
                        self->emitDebugLine(UsbDiagnosticMessages::formatEndpointDescriptor(ep->bEndpointAddress,
                                                                                             ep->bmAttributes,
                                                                                             ep->wMaxPacketSize,
                                                                                             ep->bInterval));
                    }
                    p += len;
                }
            }
            usb_host_device_close(self->dbg_client_, devH);
        }
        break;
    }
    case USB_HOST_CLIENT_EVENT_DEV_GONE:
        // IDF 4.4.x: no dev_addr field here; keep it simple and portable
        ESP_LOGI(TAG, "DEV GONE");
        self->observed_device_ready_ms_ = 0;
        self->emitDebugLine("USB diag: observed device gone");
        break;
    default:
        break;
    }
}
