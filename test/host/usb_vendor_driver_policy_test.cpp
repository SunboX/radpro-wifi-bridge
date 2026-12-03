// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "UsbVendorDriverPolicy.h"

namespace
{
using UsbVendorDriverPolicy::claimedByVendorDriver;
using UsbVendorDriverPolicy::DriverIds;
using UsbVendorDriverPolicy::shouldStartOpenPass;

// Synthetic driver tables. The IDs carry no meaning beyond being distinct.
const uint16_t kBridgePids[] = {0x1001, 0x1002};
const uint16_t kOtherPids[] = {0x2001};
const DriverIds kDrivers[] = {{0x0A01, kBridgePids, 2}, {0x0B02, kOtherPids, 1}};
constexpr size_t kDriverCount = sizeof(kDrivers) / sizeof(kDrivers[0]);

/** A device listed by any registered driver belongs to that driver. */
void testListedDeviceIsClaimed()
{
    assert(claimedByVendorDriver(0x0A01, 0x1001, kDrivers, kDriverCount));
    assert(claimedByVendorDriver(0x0A01, 0x1002, kDrivers, kDriverCount));
    assert(claimedByVendorDriver(0x0B02, 0x2001, kDrivers, kDriverCount));
}

/** VID and PID must match within the same driver table. */
void testUnlistedDeviceKeepsTheGenericPath()
{
    assert(!claimedByVendorDriver(0x0A01, 0x2001, kDrivers, kDriverCount)); // PID of another driver
    assert(!claimedByVendorDriver(0x0B02, 0x1001, kDrivers, kDriverCount));
    assert(!claimedByVendorDriver(0x0C03, 0x1001, kDrivers, kDriverCount)); // Unknown vendor
    assert(!claimedByVendorDriver(0x0A01, 0x1003, kDrivers, kDriverCount));
}

/** Unknown devices and an empty registry never block the generic path. */
void testUnknownDeviceAndEmptyRegistryAreNotClaimed()
{
    assert(!claimedByVendorDriver(0, 0, kDrivers, kDriverCount));
    assert(!claimedByVendorDriver(0x0A01, 0, kDrivers, kDriverCount));
    assert(!claimedByVendorDriver(0, 0x1001, kDrivers, kDriverCount));
    assert(!claimedByVendorDriver(0x0A01, 0x1001, kDrivers, 0));
    assert(!claimedByVendorDriver(0x0A01, 0x1001, nullptr, 0));
    const DriverIds withoutPids[] = {{0x0A01, nullptr, 0}};
    assert(!claimedByVendorDriver(0x0A01, 0x1001, withoutPids, 1));
}

/** An open pass waits for an attached device unless the host query failed. */
void testOpenPassWaitsForAnAttachedDevice()
{
    assert(!shouldStartOpenPass(true, 0));
    assert(shouldStartOpenPass(true, 1));
    assert(shouldStartOpenPass(true, 3));
    assert(shouldStartOpenPass(false, 0));
}

/**
 * The CDC task must check for a device before a pass, try the vendor driver
 * first, and refuse the generic open for a claimed device before calling it.
 */
void testOpenLoopAppliesThePolicyInOrder()
{
    std::ifstream file("lib/UsbCdcHost/UsbCdcHostAttach.cpp");
    assert(file.good());
    const std::string source((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

    const size_t task = source.find("void UsbCdcHost::cdcTask()");
    assert(task != std::string::npos);
    const size_t gate = source.find("if (!hostHasDevice())", task);
    const size_t vendorOpen = source.find("esp_usb::VCP::open(", task);
    const size_t guard = source.find("if (vendorDriverClaims(actual_vid, actual_pid))", task);
    const size_t genericOpen = source.find("cdc_acm_host_open(open_vid, open_pid", task);
    assert(gate != std::string::npos && vendorOpen != std::string::npos);
    assert(guard != std::string::npos && genericOpen != std::string::npos);
    assert(gate < vendorOpen);
    assert(vendorOpen < guard);
    assert(guard < genericOpen);
}
} // namespace

/** Runs the vendor driver policy tests. */
int main()
{
    testListedDeviceIsClaimed();
    testUnlistedDeviceKeepsTheGenericPath();
    testUnknownDeviceAndEmptyRegistryAreNotClaimed();
    testOpenPassWaitsForAnAttachedDevice();
    testOpenLoopAppliesThePolicyInOrder();
    std::cout << "usb vendor driver policy tests passed\n";
    return 0;
}
