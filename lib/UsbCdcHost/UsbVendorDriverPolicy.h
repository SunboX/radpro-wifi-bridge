// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <cstdint>

namespace UsbVendorDriverPolicy
{
// Poll period while the USB host lists no device. Enumeration takes several
// hundred milliseconds, so 25 ms adds no noticeable attach latency.
constexpr uint32_t kAttachPollIntervalMs = 25;

/**
 * VID/PID table of one vendor (VCP) driver registered with the VCP service.
 */
struct DriverIds
{
    uint16_t vid;         ///< USB vendor ID the driver supports.
    const uint16_t *pids; ///< Supported product IDs. Not owned, must outlive this entry.
    size_t pidCount;      ///< Number of entries in `pids`.
};

/**
 * Tells whether a registered vendor driver claims a device.
 *
 * The generic CDC-ACM path issues the same open call as the vendor driver but
 * installs no vendor requests. For a claimed device it cannot succeed where
 * the vendor driver failed. On a UART bridge it leaves baud rate and modem
 * lines unconfigured, so the link opens and stays silent.
 *
 * @param vid Vendor ID of the device. 0 means not known yet.
 * @param pid Product ID of the device. 0 means not known yet.
 * @param drivers Registered driver tables. May be null when driverCount is 0.
 * @param driverCount Number of entries in `drivers`.
 * @return true when one driver lists this VID/PID pair, false otherwise and
 *         for an unknown device.
 */
inline bool claimedByVendorDriver(uint16_t vid, uint16_t pid, const DriverIds *drivers, size_t driverCount)
{
    if (!vid || !pid || !drivers)
    {
        return false;
    }
    for (size_t driver = 0; driver < driverCount; ++driver)
    {
        if (drivers[driver].vid != vid || !drivers[driver].pids)
        {
            continue;
        }
        for (size_t index = 0; index < drivers[driver].pidCount; ++index)
        {
            if (drivers[driver].pids[index] == pid)
            {
                return true;
            }
        }
    }
    return false;
}

/**
 * Decides whether the open loop may start a pass over its driver candidates.
 *
 * A pass tries the vendor driver first and each attempt waits for a device.
 * Started without a device, the detector can enumerate after the vendor
 * attempt has timed out and is then taken by a later candidate.
 *
 * @param addressQueryOk Whether the USB host returned its device list.
 * @param attachedDeviceCount Number of devices the host lists. Ignored when
 *        the query failed.
 * @return true when a device is attached. Also true when the query failed, so
 *         the open call itself reports the absence.
 */
inline bool shouldStartOpenPass(bool addressQueryOk, int attachedDeviceCount)
{
    return !addressQueryOk || attachedDeviceCount > 0;
}
} // namespace UsbVendorDriverPolicy
