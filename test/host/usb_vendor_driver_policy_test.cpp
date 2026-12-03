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
using UsbVendorDriverPolicy::attemptMatchesDevice;
using UsbVendorDriverPolicy::claimedByVendorDriver;
using UsbVendorDriverPolicy::DriverIds;
using UsbVendorDriverPolicy::findClaimingDriver;
using UsbVendorDriverPolicy::resolveDeviceId;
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

/** The lookup returns the claiming driver's index so its open function can run. */
void testFindClaimingDriverReturnsTheIndex()
{
    assert(findClaimingDriver(0x0A01, 0x1002, kDrivers, kDriverCount) == 0);
    assert(findClaimingDriver(0x0B02, 0x2001, kDrivers, kDriverCount) == 1);
    assert(findClaimingDriver(0x0C03, 0x1001, kDrivers, kDriverCount) == kDriverCount);
    assert(findClaimingDriver(0, 0, kDrivers, kDriverCount) == kDriverCount);
    assert(findClaimingDriver(0x0A01, 0x1001, nullptr, 0) == 0);
}

/**
 * An "any device" pass must identify the device by its enumerated descriptor
 * before the NEW_DEV callback has recorded it (issue #27 race), and must not
 * trust a stale connection ID over either.
 */
void testDeviceIdPrefersTheEnumeratedDevice()
{
    assert(resolveDeviceId(0x0A01, 0x0B02, 0x0C03, 0x0D04) == 0x0A01); // Requested pair wins.
    assert(resolveDeviceId(0, 0x0B02, 0, 0) == 0x0B02);                // Not observed yet.
    assert(resolveDeviceId(0, 0x0B02, 0x0C03, 0x0D04) == 0x0B02);      // Observed ID may be stale.
    assert(resolveDeviceId(0, 0, 0x0C03, 0x0D04) == 0x0C03);           // Descriptor unreadable.
    assert(resolveDeviceId(0, 0, 0, 0x0D04) == 0x0D04);
    assert(resolveDeviceId(0, 0, 0, 0) == 0);
}

/** Attempts for a pair that is not attached are skipped once the device is known. */
void testAttemptsForOtherDevicesAreSkipped()
{
    assert(attemptMatchesDevice(0x0A01, 0x1001, 0x0A01, 0x1001));
    assert(attemptMatchesDevice(0, 0, 0x0A01, 0x1001));      // Any device.
    assert(attemptMatchesDevice(0x0A01, 0, 0x0A01, 0x1001)); // VID-only filter.
    assert(!attemptMatchesDevice(0x0A01, 0x1001, 0x0B02, 0x2001));
    assert(!attemptMatchesDevice(0x0A01, 0x1002, 0x0A01, 0x1001));
    assert(!attemptMatchesDevice(0x0B02, 0, 0x0A01, 0x1001));
    assert(attemptMatchesDevice(0x0A01, 0x1001, 0, 0));      // Unknown device: try.
    assert(attemptMatchesDevice(0x0A01, 0x1001, 0x0B02, 0)); // Half-known counts as unknown.
}

/**
 * Reads a repository file.
 *
 * @param path Path relative to the repository root.
 * @return File contents. Asserts when the file cannot be opened.
 */
std::string readSource(const char *path)
{
    std::ifstream file(path);
    assert(file.good());
    return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
}

/**
 * The CDC task must identify the enumerated device before a pass, skip
 * attempts for other devices, open a claimed device only through its vendor
 * driver, and leave it before the VCP service and the generic open run.
 */
void testOpenLoopAppliesThePolicyInOrder()
{
    const std::string source = readSource("lib/UsbCdcHost/UsbCdcHostAttach.cpp");

    const size_t task = source.find("void UsbCdcHost::cdcTask()");
    assert(task != std::string::npos);
    const size_t gate = source.find("if (!enumeratedDevice(enumeratedVid, enumeratedPid))", task);
    const size_t match = source.find("attemptMatchesDevice(vid, pid, enumeratedVid, enumeratedPid)", task);
    const size_t claim = source.find("claimingVendorDriver(actual_vid, actual_pid)", task);
    const size_t vendorOpen = source.find("openVendorDriver(vendorDriver, actual_pid", task);
    const size_t vendorLeave = source.find("return false;", vendorOpen);
    const size_t vcpOpen = source.find("esp_usb::VCP::open(", task);
    const size_t genericOpen = source.find("cdc_acm_host_open(open_vid, open_pid", task);
    assert(gate != std::string::npos && match != std::string::npos && claim != std::string::npos);
    assert(vendorOpen != std::string::npos && vcpOpen != std::string::npos && genericOpen != std::string::npos);
    assert(gate < match);
    assert(match < claim);
    assert(claim < vendorOpen);
    assert(vendorLeave < vcpOpen);
    assert(vcpOpen < genericOpen);
}

/**
 * enumeratedDevice() and the NEW_DEV callback open the same device through
 * the descriptor client, which the USB host library allows only once at a
 * time. Both must hold descriptor_mutex_ around their open.
 */
void testDescriptorReadsAreSerialized()
{
    const std::string source = readSource("lib/UsbCdcHost/UsbCdcHostAttach.cpp");

    const size_t read = source.find("bool UsbCdcHost::enumeratedDevice(");
    assert(read != std::string::npos);
    const size_t readLock = source.find("xSemaphoreTake(descriptor_mutex_", read);
    const size_t readOpen = source.find("usb_host_device_open(dbg_client_", read);
    const size_t readUnlock = source.find("xSemaphoreGive(descriptor_mutex_)", read);
    assert(readLock < readOpen && readOpen < readUnlock);

    const size_t callback = source.find("void UsbCdcHost::DbgClientCb(");
    assert(callback != std::string::npos);
    const size_t callbackLock = source.find("xSemaphoreTake(self->descriptor_mutex_", callback);
    const size_t callbackOpen = source.find("usb_host_device_open(self->dbg_client_", callback);
    const size_t callbackUnlock = source.find("xSemaphoreGive(self->descriptor_mutex_)", callback);
    assert(callbackLock < callbackOpen && callbackOpen < callbackUnlock);
}
} // namespace

/** Runs the vendor driver policy tests. */
int main()
{
    testListedDeviceIsClaimed();
    testUnlistedDeviceKeepsTheGenericPath();
    testUnknownDeviceAndEmptyRegistryAreNotClaimed();
    testOpenPassWaitsForAnAttachedDevice();
    testFindClaimingDriverReturnsTheIndex();
    testDeviceIdPrefersTheEnumeratedDevice();
    testAttemptsForOtherDevicesAreSkipped();
    testOpenLoopAppliesThePolicyInOrder();
    testDescriptorReadsAreSerialized();
    std::cout << "usb vendor driver policy tests passed\n";
    return 0;
}
