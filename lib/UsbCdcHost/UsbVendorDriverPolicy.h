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
 * Finds the registered vendor driver that claims a device.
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
 * @return Index of the first driver that lists this VID/PID pair, or
 *         driverCount when none does or the device is unknown.
 */
inline size_t findClaimingDriver(uint16_t vid, uint16_t pid, const DriverIds *drivers, size_t driverCount)
{
    if (!vid || !pid || !drivers)
    {
        return driverCount;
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
                return driver;
            }
        }
    }
    return driverCount;
}

/**
 * Tells whether a registered vendor driver claims a device.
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
    return findClaimingDriver(vid, pid, drivers, driverCount) < driverCount;
}

/**
 * Picks the vendor or product ID that decides how an open pass treats a device.
 *
 * An open pass for "any device" knows nothing about the device it is about to
 * open. The ID read from the enumerated device itself is authoritative. The ID
 * the descriptor client recorded on NEW_DEV can lag behind enumeration, and
 * the ID of the last connection can belong to an earlier device, so both only
 * fill in while the enumerated device could not be read.
 *
 * @param requested ID passed to the open call, 0 for any device.
 * @param enumerated ID read from the enumerated device's descriptor, 0 when
 *        it could not be read.
 * @param observed ID the descriptor client last recorded, 0 when none.
 * @param connected ID of the last connection, 0 when none.
 * @return The first non-zero value in that order, or 0 when all are unknown.
 */
inline uint16_t resolveDeviceId(uint16_t requested, uint16_t enumerated, uint16_t observed, uint16_t connected)
{
    if (requested)
    {
        return requested;
    }
    if (enumerated)
    {
        return enumerated;
    }
    if (observed)
    {
        return observed;
    }
    return connected;
}

/**
 * Tells whether an open attempt for a requested VID/PID pair can match the
 * enumerated device.
 *
 * The build leaves ESP-IDF's external hub support (CONFIG_USB_HOST_HUBS_SUPPORTED)
 * off, so the host lists at most one device. An
 * attempt for a pair that differs from it can only time out, and for a pair a
 * vendor driver claims it would report a misleading vendor open failure.
 *
 * @param requestedVid Vendor ID of the attempt, 0 for any.
 * @param requestedPid Product ID of the attempt, 0 for any.
 * @param enumeratedVid Vendor ID read from the enumerated device, 0 when unknown.
 * @param enumeratedPid Product ID read from the enumerated device, 0 when unknown.
 * @return false only when both enumerated IDs are known and a requested,
 *         non-zero ID differs from them; true otherwise.
 */
inline bool attemptMatchesDevice(uint16_t requestedVid,
                                 uint16_t requestedPid,
                                 uint16_t enumeratedVid,
                                 uint16_t enumeratedPid)
{
    if (!enumeratedVid || !enumeratedPid)
    {
        return true;
    }
    if (requestedVid && requestedVid != enumeratedVid)
    {
        return false;
    }
    return !requestedPid || requestedPid == enumeratedPid;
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
