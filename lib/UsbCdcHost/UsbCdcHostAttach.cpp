// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// UsbCdcHost device attach: the CDC task that finds and opens a detector
// through a vendor (VCP) driver or the generic CDC-ACM driver, and the
// descriptor logging client that records newly enumerated devices.

#include "UsbCdcHostInternal.h"
#include <new>

using namespace esp_usb; // so VCP and CH34x are found
using UsbCdcHostDetail::kTxSettleTicks;
#if __has_include("usb/vcp_ch34x.hpp")
using UsbCdcHostDetail::Ch34xVcpDriver;
#endif

namespace
{
/** USB vendor ID of WCH (Nanjing Qinheng), maker of the CH34x adapters. */
constexpr uint16_t kCh34xVid = 0x1A86;

#if __has_include("usb/vcp_ch34x.hpp")
/**
 * Constructs one vendor driver, as VCP::register_driver<T>() does, but lets
 * its error through instead of turning it into nullptr.
 *
 * @tparam T Vendor driver type registered with the VCP service.
 * @param pid Product ID from the driver's `pids`.
 * @param cfg Device configuration. Must not be null; read during the call.
 * @param interfaceIdx USB interface number to claim.
 * @return The opened device, owned by the caller. Never null.
 * @throws esp_err_t The driver's open error, for example ESP_ERR_NOT_FOUND.
 * @throws std::bad_alloc When the device object cannot be allocated.
 */
template <class T>
CdcAcmDevice *constructVendorDriver(uint16_t pid, const cdc_acm_host_device_config_t *cfg, uint8_t interfaceIdx)
{
    return new T(pid, cfg, interfaceIdx);
}

// Vendor drivers registered in begin(). Keep both tables in step with the
// VCP::register_driver calls there; entry i of one belongs to entry i of the other.
using VendorOpenFn = CdcAcmDevice *(*)(uint16_t pid, const cdc_acm_host_device_config_t *cfg, uint8_t interfaceIdx);
const UsbVendorDriverPolicy::DriverIds kVendorDriverIds[] = {
    {Ch34xVcpDriver::vid, Ch34xVcpDriver::pids.values,
     sizeof(Ch34xVcpDriver::pids.values) / sizeof(Ch34xVcpDriver::pids.values[0])}};
const VendorOpenFn kVendorDriverOpen[] = {&constructVendorDriver<Ch34xVcpDriver>};
static_assert(sizeof(kVendorDriverIds) / sizeof(kVendorDriverIds[0]) ==
                  sizeof(kVendorDriverOpen) / sizeof(kVendorDriverOpen[0]),
              "Every vendor driver needs its ID table and its open function");
constexpr size_t kVendorDriverCount = sizeof(kVendorDriverIds) / sizeof(kVendorDriverIds[0]);
#else
constexpr size_t kVendorDriverCount = 0;
#endif

/**
 * Finds the vendor driver registered in begin() that claims a device.
 * Pure table lookup; safe from any task. Called from the CDC task.
 *
 * @param vid Vendor ID of the device, 0 when unknown.
 * @param pid Product ID of the device, 0 when unknown.
 * @return Index into the vendor driver tables, or kVendorDriverCount when no
 *         driver claims the device and it may use the generic CDC-ACM path.
 */
size_t claimingVendorDriver(uint16_t vid, uint16_t pid)
{
#if __has_include("usb/vcp_ch34x.hpp")
    return UsbVendorDriverPolicy::findClaimingDriver(vid, pid, kVendorDriverIds, kVendorDriverCount);
#else
    (void)vid;
    (void)pid;
    return kVendorDriverCount;
#endif
}

/**
 * Opens a device through the vendor driver that claims it. Unlike VCP::open()
 * it reports the driver's error, which the open failure diagnostic shows.
 * Called from the CDC task. Blocks for up to cfg->connection_timeout_ms while
 * the CDC-ACM driver looks for the device.
 *
 * @param driver Index from claimingVendorDriver(), below kVendorDriverCount.
 * @param pid Product ID of the device.
 * @param cfg Device configuration. Must not be null; read during the call.
 * @param interfaceIdx USB interface number to claim.
 * @param error Receives ESP_OK on success, otherwise the install or open
 *        error, ESP_ERR_NO_MEM on allocation failure, or ESP_ERR_INVALID_ARG
 *        for an index out of range.
 * @return The opened device, owned by the caller, or nullptr on failure.
 */
CdcAcmDevice *openVendorDriver(size_t driver,
                               uint16_t pid,
                               const cdc_acm_host_device_config_t *cfg,
                               uint8_t interfaceIdx,
                               esp_err_t &error)
{
#if __has_include("usb/vcp_ch34x.hpp")
    if (driver >= kVendorDriverCount)
    {
        error = ESP_ERR_INVALID_ARG;
        return nullptr;
    }
    // VCP::open() installs the CDC-ACM driver on first use. This path skips
    // VCP::open(), so it does the same. ESP_ERR_INVALID_STATE means installed.
    const esp_err_t installError = cdc_acm_host_install(nullptr);
    if (installError != ESP_OK && installError != ESP_ERR_INVALID_STATE)
    {
        error = installError;
        return nullptr;
    }
    try
    {
        CdcAcmDevice *device = kVendorDriverOpen[driver](pid, cfg, interfaceIdx);
        error = ESP_OK;
        return device;
    }
    catch (esp_err_t thrown)
    {
        error = thrown;
    }
    catch (const std::bad_alloc &)
    {
        error = ESP_ERR_NO_MEM;
    }
    return nullptr;
#else
    (void)driver;
    (void)pid;
    (void)cfg;
    (void)interfaceIdx;
    error = ESP_ERR_NOT_SUPPORTED;
    return nullptr;
#endif
}

// How long enumeratedDevice() waits for the descriptor client's NEW_DEV
// callback to release the device. The callback logs a few descriptor lines.
constexpr uint32_t kDescriptorLockTimeoutMs = 100;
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
            // CH340 on cold boot). ESP-IDF 5.5.5 usbh_devs_addr_list_fill() lists only
            // configured devices without an enumeration lock, so a listed device is ready
            // and the vendor driver's open finds it on the first try.
            uint16_t enumeratedVid = 0;
            uint16_t enumeratedPid = 0;
            if (!enumeratedDevice(enumeratedVid, enumeratedPid))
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
             * Finishes a successful vendor (VCP) open: records the device,
             * configures DTR/RTS and 8N1 at target_baud_, arms the TX settle
             * delay, bumps the connection generation, and calls on_connected_
             * on this CDC task.
             *
             * @param device Opened device. Must not be null; this host takes
             *        ownership and stores it in vcp_dev_.
             * @param vid Vendor ID recorded for the connection.
             * @param pid Product ID recorded for the connection.
             * @return Always true, so callers can return its result.
             */
            auto attach_vcp = [&](CdcAcmDevice *device, uint16_t vid, uint16_t pid) -> bool {
                vcp_dev_ = device;
                use_vcp_ = true;
                connected_vid_ = vid;
                connected_pid_ = pid;
                ESP_LOGI(TAG, "CDC/VCP device opened (iface=%u, VID=0x%04X PID=0x%04X)", opened_intf_idx_, vid, pid);
                emitDebugLine(UsbDiagnosticMessages::formatOpenSuccess("VCP", opened_intf_idx_, connected_vid_, connected_pid_));
                adapter_version_ = 0;
                if (vid == kCh34xVid)
                {
                    // Vendor IN request 0x5F returns the chip version in byte 0 (Linux drivers/usb/serial/ch341.c,
                    // CH341_REQ_READ_VERSION). Line-coding support differs by version (Linux writes the LCR register
                    // only from version 0x30), so the bootloader handshake reports it. Blocks for one control
                    // transfer (CDC_ACM_CTRL_TIMEOUT_MS at most); a failure only leaves the version unknown.
                    uint8_t version[2] = {};
                    if (vcp_dev_->send_custom_request(0xC0, 0x5F, 0, 0, sizeof(version), version) == ESP_OK)
                    {
                        adapter_version_ = version[0];
                    }
                    emitDebugLine(UsbDiagnosticMessages::formatAdapterVersion(adapter_version_.load()));
                }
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
            };

            /**
             * Tries to open one VID/PID pair over every interface candidate.
             * A device that a vendor driver claims is opened only through
             * that driver. Any other device goes through the registered VCP
             * drivers and then the generic CDC-ACM driver. On success the
             * device is configured and on_connected_ runs on this CDC task.
             *
             * The device is identified by the requested pair, else by the
             * VID/PID read from the enumerated device, else by the ID the
             * descriptor client recorded (UsbVendorDriverPolicy::resolveDeviceId).
             * An "any device" pass therefore knows a claimed device before it
             * opens anything and cannot hand it to the generic driver.
             *
             * Blocking: each of up to six open calls (vendor or VCP, and
             * generic, three interfaces each) polls for about
             * kConnectionTimeoutMs (150 ms, in 50 ms steps) when no matching
             * device answers. VCP::open() with a VID/PID that no registered
             * driver lists returns at once. VCP::open() rethrows ESP_ERR_NO_MEM
             * as std::bad_alloc, which nothing here catches.
             *
             * A requested pair that differs from the enumerated device is
             * skipped without an open call (UsbVendorDriverPolicy::attemptMatchesDevice).
             *
             * @param vid Vendor ID to open, 0 for any device.
             * @param pid Product ID to open, 0 for any device.
             * @return true when a device was opened and dev_ or vcp_dev_ is set.
             */
            auto try_open = [&](uint16_t vid, uint16_t pid) -> bool {
                if (!UsbVendorDriverPolicy::attemptMatchesDevice(vid, pid, enumeratedVid, enumeratedPid))
                {
                    return false;
                }
                const uint16_t open_vid = vid ? vid : CDC_HOST_ANY_VID;
                const uint16_t open_pid = pid ? pid : CDC_HOST_ANY_PID;
                const uint16_t actual_vid =
                    UsbVendorDriverPolicy::resolveDeviceId(vid, enumeratedVid, last_observed_vid_, connected_vid_);
                const uint16_t actual_pid =
                    UsbVendorDriverPolicy::resolveDeviceId(pid, enumeratedPid, last_observed_pid_, connected_pid_);

                // The generic path repeats the vendor driver's open call without its
                // vendor requests, so a UART bridge would open with no baud rate set.
                // A claimed device stays closed until its vendor driver opens it.
                const size_t vendorDriver = claimingVendorDriver(actual_vid, actual_pid);
                if (vendorDriver < kVendorDriverCount)
                {
                    esp_err_t vendorError = ESP_OK;
                    for (uint8_t iface : kIfaceCandidates)
                    {
                        opened_intf_idx_ = iface;
                        esp_err_t error = ESP_OK;
                        CdcAcmDevice *v = openVendorDriver(vendorDriver, actual_pid, &dev_cfg, iface, error);
                        if (v)
                        {
                            return attach_vcp(v, actual_vid, actual_pid);
                        }
                        // The data interface is the first candidate; later ones
                        // only add ESP_ERR_NOT_FOUND for interfaces that do not exist.
                        if (iface == kFirstInterfaceCandidate)
                        {
                            vendorError = error;
                        }
                    }
                    // Report each observed device and error once, not on every pass.
                    const uint32_t observedSeq = observed_device_seq_;
                    if (observedSeq != vendor_failure_logged_seq_ || vendorError != vendor_failure_logged_err_)
                    {
                        vendor_failure_logged_seq_ = observedSeq;
                        vendor_failure_logged_err_ = vendorError;
                        emitDebugLine(UsbDiagnosticMessages::formatVendorOpenFailure(actual_vid,
                                                                                     actual_pid,
                                                                                     esp_err_to_name(vendorError)));
                    }
                    return false;
                }

#if __has_include("usb/vcp.hpp")
                // Unknown devices: the VCP service tries every registered driver.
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
                            return attach_vcp(v, actual_vid, actual_pid);
                        }
                    }
                }
#endif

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

bool UsbCdcHost::enumeratedDevice(uint16_t &vid, uint16_t &pid) const
{
    vid = 0;
    pid = 0;
    uint8_t address = 0;
    int count = 0;
    // usb_host_device_addr_list_fill() (ESP-IDF 5.5) fills at most list_len
    // addresses and returns that count, so count is 0 or 1 and `address` is
    // the device to identify.
    const bool ok = usb_host_device_addr_list_fill(sizeof(address), &address, &count) == ESP_OK;
    if (!UsbVendorDriverPolicy::shouldStartOpenPass(ok, count))
    {
        return false;
    }
    if (!ok || count <= 0 || !dbg_client_ || !descriptor_mutex_)
    {
        return true;
    }
    // Lock timeout: the open pass then identifies the device by the ID the
    // NEW_DEV callback records, which it does before logging descriptors.
    if (xSemaphoreTake(descriptor_mutex_, pdMS_TO_TICKS(kDescriptorLockTimeoutMs)) != pdTRUE)
    {
        return true;
    }
    usb_device_handle_t handle = nullptr;
    if (usb_host_device_open(dbg_client_, address, &handle) == ESP_OK)
    {
        const usb_device_desc_t *descriptor = nullptr;
        if (usb_host_get_device_descriptor(handle, &descriptor) == ESP_OK && descriptor)
        {
            vid = descriptor->idVendor;
            pid = descriptor->idProduct;
        }
        (void)usb_host_device_close(dbg_client_, handle);
    }
    xSemaphoreGive(descriptor_mutex_);
    return true;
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
        // enumeratedDevice() on the CDC task opens the same device through this
        // client and holds the lock for three non-blocking library calls, so
        // this wait is short. Without the lock one of the two opens would fail
        // with ESP_ERR_INVALID_STATE.
        const bool locked = self->descriptor_mutex_ && xSemaphoreTake(self->descriptor_mutex_, portMAX_DELAY) == pdTRUE;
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
        if (locked)
        {
            xSemaphoreGive(self->descriptor_mutex_);
        }
        break;
    }
    case USB_HOST_CLIENT_EVENT_DEV_GONE:
        // The event carries only the device handle, not the address or VID/PID.
        ESP_LOGI(TAG, "DEV GONE");
        self->observed_device_ready_ms_ = 0;
        self->emitDebugLine("USB diag: observed device gone");
        break;
    default:
        break;
    }
}
