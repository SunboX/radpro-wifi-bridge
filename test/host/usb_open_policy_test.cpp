// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>

#include "UsbOpenPolicy.h"

namespace
{
void testCh34xAlwaysNeedsVendorDriver()
{
    using UsbOpenPolicy::requiresVendorDriver;
    for (const uint16_t pid : {0x7522, 0x7523, 0x5523, 0x55D3, 0x55D4})
    {
        assert(requiresVendorDriver(0x1A86, pid));
    }
}

void testOtherDevicesKeepGenericCdcFallback()
{
    using UsbOpenPolicy::requiresVendorDriver;
    assert(!requiresVendorDriver(0x0483, 0x5740)); // STM32 CDC (FNIRSI GC-01)
    assert(!requiresVendorDriver(0x1A86, 0x8040)); // unrelated QinHeng product
    assert(!requiresVendorDriver(0x10C4, 0x7523)); // PID alone is not enough
    assert(!requiresVendorDriver(0, 0));
}
} // namespace

int main()
{
    testCh34xAlwaysNeedsVendorDriver();
    testOtherDevicesKeepGenericCdcFallback();
    std::cout << "usb_open_policy_test passed\n";
    return 0;
}
