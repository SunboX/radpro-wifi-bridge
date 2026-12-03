/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <cstdint>

namespace UsbOpenPolicy
{
constexpr uint16_t kQinhengVid = 0x1A86;

// WCH CH34x bridges need vendor-specific control requests (baud rate, line
// coding, modem lines). They expose a plain vendor-class interface, so the
// generic CDC-ACM driver can still open the endpoints, but it cannot configure
// the UART: the detector never receives a valid frame and never answers.
inline bool requiresVendorDriver(uint16_t vid, uint16_t pid)
{
    if (vid != kQinhengVid)
        return false;
    switch (pid)
    {
    case 0x7522: // CH340
    case 0x7523: // CH340 (most common)
    case 0x5523: // CH341
    case 0x55D3: // CH9102X
    case 0x55D4: // CH9102F
        return true;
    default:
        return false;
    }
}
} // namespace UsbOpenPolicy
