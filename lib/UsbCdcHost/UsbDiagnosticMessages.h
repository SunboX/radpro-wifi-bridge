/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <cstdio>

namespace UsbDiagnosticMessages
{
/**
 * Formats the diagnostic line for a newly enumerated USB device. Called from
 * the descriptor client callback on the "usb_dbg" task.
 *
 * @param address USB device address assigned by the host.
 * @param vid Vendor ID from the device descriptor.
 * @param pid Product ID from the device descriptor.
 * @param deviceClass bDeviceClass from the device descriptor.
 * @return Line of at most 95 characters (96-byte stack buffer). Allocates the
 *         returned String on the heap.
 */
inline String formatObservedDevice(uint8_t address, uint16_t vid, uint16_t pid, uint8_t deviceClass)
{
    char buffer[96];
    std::snprintf(buffer,
                  sizeof(buffer),
                  "USB diag: observed addr=%u VID=0x%04X PID=0x%04X class=0x%02X",
                  static_cast<unsigned>(address),
                  static_cast<unsigned>(vid),
                  static_cast<unsigned>(pid),
                  static_cast<unsigned>(deviceClass));
    return String(buffer);
}

/**
 * Formats the diagnostic line for one interface descriptor.
 *
 * @param interfaceNumber bInterfaceNumber.
 * @param interfaceClass bInterfaceClass.
 * @param subClass bInterfaceSubClass.
 * @param protocol bInterfaceProtocol.
 * @return Line of at most 95 characters (96-byte stack buffer).
 */
inline String formatInterfaceDescriptor(uint8_t interfaceNumber,
                                        uint8_t interfaceClass,
                                        uint8_t subClass,
                                        uint8_t protocol)
{
    char buffer[96];
    std::snprintf(buffer,
                  sizeof(buffer),
                  "USB diag: IF#%u class=0x%02X sub=0x%02X proto=0x%02X",
                  static_cast<unsigned>(interfaceNumber),
                  static_cast<unsigned>(interfaceClass),
                  static_cast<unsigned>(subClass),
                  static_cast<unsigned>(protocol));
    return String(buffer);
}

/**
 * Formats the diagnostic line for one endpoint descriptor.
 *
 * @param endpointAddress bEndpointAddress, bit 7 set for IN endpoints.
 * @param attributes bmAttributes (transfer type in bits 0-1).
 * @param maxPacketSize wMaxPacketSize in bytes.
 * @param interval bInterval polling interval in frames or microframes.
 * @return Line of at most 111 characters (112-byte stack buffer).
 */
inline String formatEndpointDescriptor(uint8_t endpointAddress,
                                       uint8_t attributes,
                                       uint16_t maxPacketSize,
                                       uint8_t interval)
{
    char buffer[112];
    std::snprintf(buffer,
                  sizeof(buffer),
                  "USB diag: EP addr=0x%02X attr=0x%02X maxPkt=%u interval=%u",
                  static_cast<unsigned>(endpointAddress),
                  static_cast<unsigned>(attributes),
                  static_cast<unsigned>(maxPacketSize),
                  static_cast<unsigned>(interval));
    return String(buffer);
}

/**
 * Formats the summary logged once per observed device when no open attempt
 * succeeded. Called from the CDC task.
 *
 * @param vid Vendor ID of the last observed device.
 * @param pid Product ID of the last observed device.
 * @param deviceClass bDeviceClass of the last observed device.
 * @param allowlisted Whether the VID/PID allowlist admits the device.
 * @param firstInterface First interface number tried.
 * @param lastInterface Last interface number tried, inclusive.
 * @return Line of at most 127 characters (128-byte stack buffer).
 */
inline String formatOpenFailureSummary(uint16_t vid,
                                       uint16_t pid,
                                       uint8_t deviceClass,
                                       bool allowlisted,
                                       uint8_t firstInterface,
                                       uint8_t lastInterface)
{
    char buffer[128];
    std::snprintf(buffer,
                  sizeof(buffer),
                  "USB diag: open failed for VID=0x%04X PID=0x%04X class=0x%02X allowlisted=%s ifaces=%u-%u",
                  static_cast<unsigned>(vid),
                  static_cast<unsigned>(pid),
                  static_cast<unsigned>(deviceClass),
                  allowlisted ? "yes" : "no",
                  static_cast<unsigned>(firstInterface),
                  static_cast<unsigned>(lastInterface));
    return String(buffer);
}

/**
 * Formats the diagnostic line with the chip version of a CH34x adapter.
 * Called from the CDC task after a vendor open.
 *
 * @param version Version byte from vendor request 0x5F; 0 when the request failed.
 * @return Line of at most 47 characters.
 */
inline String formatAdapterVersion(uint8_t version)
{
    char buffer[48];
    if (version)
    {
        std::snprintf(buffer, sizeof(buffer), "USB diag: CH34x chip version 0x%02X", static_cast<unsigned>(version));
    }
    else
    {
        std::snprintf(buffer, sizeof(buffer), "USB diag: CH34x chip version unknown");
    }
    return String(buffer);
}

/**
 * Formats the diagnostic line for a successful open. Called from the CDC task.
 *
 * @param transport Driver label such as "VCP" or "CDC". Null prints "CDC".
 *        Not retained.
 * @param interfaceIndex Interface number that was opened.
 * @param vid Vendor ID recorded for the connection.
 * @param pid Product ID recorded for the connection.
 * @return Line of at most 111 characters (112-byte stack buffer); a longer
 *         transport label is truncated by snprintf.
 */
inline String formatOpenSuccess(const char *transport, uint8_t interfaceIndex, uint16_t vid, uint16_t pid)
{
    char buffer[112];
    std::snprintf(buffer,
                  sizeof(buffer),
                  "USB diag: %s open OK iface=%u VID=0x%04X PID=0x%04X",
                  transport ? transport : "CDC",
                  static_cast<unsigned>(interfaceIndex),
                  static_cast<unsigned>(vid),
                  static_cast<unsigned>(pid));
    return String(buffer);
}
/**
 * Formats the diagnostic line for a failed vendor driver open. Called from the
 * CDC task once per observed device and error, not on every retry pass.
 *
 * @param vid Vendor ID of the device the vendor driver claims.
 * @param pid Product ID of the device the vendor driver claims.
 * @param error Name of the esp_err_t the driver returned, for example from
 *        esp_err_to_name(). Null prints "unknown". Not retained.
 * @return Line of at most 127 characters (128-byte stack buffer); a longer
 *         error name is truncated by snprintf.
 */
inline String formatVendorOpenFailure(uint16_t vid, uint16_t pid, const char *error)
{
    char buffer[128];
    std::snprintf(buffer,
                  sizeof(buffer),
                  "USB diag: vendor VCP open failed for VID=0x%04X PID=0x%04X (%s); retrying without CDC fallback",
                  static_cast<unsigned>(vid),
                  static_cast<unsigned>(pid),
                  error ? error : "unknown");
    return String(buffer);
}
} // namespace UsbDiagnosticMessages
