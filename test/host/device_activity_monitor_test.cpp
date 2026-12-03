// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>

#include "DeviceHealth/DeviceActivityMonitor.h"

namespace
{
/** A detector reporting power off raises the PowerOff fault, which suppresses pulse count, rate, and dose telemetry but not the power state itself. */
void testPowerOffTriggersTelemetryFault()
{
    DeviceActivityMonitor monitor;

    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "0", true, 1000);

    assert(monitor.fault() == DeviceActivityFault::PowerOff);
    assert(monitor.hasFault());
    assert(monitor.shouldSuppressTelemetry(DeviceManager::CommandType::TubePulseCount));
    assert(monitor.shouldSuppressTelemetry(DeviceManager::CommandType::TubeRate));
    assert(monitor.shouldSuppressTelemetry(DeviceManager::CommandType::TubeDoseRate));
    assert(!monitor.shouldSuppressTelemetry(DeviceManager::CommandType::DevicePower));
}

/** A later power-on reply clears the PowerOff fault. */
void testPowerOnClearsPowerFault()
{
    DeviceActivityMonitor monitor;

    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "0", true, 1000);
    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "1", true, 1500);

    assert(monitor.fault() == DeviceActivityFault::None);
    assert(!monitor.hasFault());
}

/** An unchanged pulse count raises StalePulseCount only once the stale timeout has elapsed, and then suppresses telemetry. */
void testStalePulseCountTriggersAfterTimeout()
{
    DeviceActivityMonitor monitor;
    monitor.setStalePulseTimeoutMs(5000);

    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "347925", true, 1000);
    monitor.evaluate(5999);

    assert(monitor.fault() == DeviceActivityFault::None);

    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "347925", true, 6000);

    assert(monitor.fault() == DeviceActivityFault::StalePulseCount);
    assert(monitor.hasFault());
    assert(monitor.shouldSuppressTelemetry(DeviceManager::CommandType::TubeRate));
}

/** An advancing pulse count clears the StalePulseCount fault. */
void testPulseCountAdvanceClearsStaleFault()
{
    DeviceActivityMonitor monitor;
    monitor.setStalePulseTimeoutMs(5000);

    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "347925", true, 1000);
    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "347925", true, 6000);
    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "347926", true, 6500);

    assert(monitor.fault() == DeviceActivityFault::None);
    assert(!monitor.hasFault());
}

/** After telemetry was received, a second consecutive telemetry failure at least the timeout after the last success raises TelemetryTimeout; a single failure does not. */
void testRepeatedTelemetryFailuresTriggerFaultAfterKnownTelemetry()
{
    DeviceActivityMonitor monitor;
    monitor.setMissingTelemetryTimeoutMs(5000);

    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "1", true, 1000);
    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "347929", true, 1200);
    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "", false, 6100);

    assert(monitor.fault() == DeviceActivityFault::None);

    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "", false, 6200);

    assert(monitor.fault() == DeviceActivityFault::TelemetryTimeout);
    assert(monitor.hasFault());
    assert(monitor.shouldSuppressTelemetry(DeviceManager::CommandType::TubeRate));
}

/** A successful telemetry reply clears the TelemetryTimeout fault. */
void testTelemetrySuccessClearsTelemetryTimeoutFault()
{
    DeviceActivityMonitor monitor;
    monitor.setMissingTelemetryTimeoutMs(5000);

    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "1", true, 1000);
    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "347929", true, 1200);
    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "", false, 6100);
    monitor.onCommandResult(DeviceManager::CommandType::TubePulseCount, "", false, 6200);
    monitor.onCommandResult(DeviceManager::CommandType::DevicePower, "1", true, 6500);

    assert(monitor.fault() == DeviceActivityFault::None);
    assert(!monitor.hasFault());
}
} // namespace

/**
 * Runs the device activity monitor tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testPowerOffTriggersTelemetryFault();
    testPowerOnClearsPowerFault();
    testStalePulseCountTriggersAfterTimeout();
    testPulseCountAdvanceClearsStaleFault();
    testRepeatedTelemetryFailuresTriggerFaultAfterKnownTelemetry();
    testTelemetrySuccessClearsTelemetryTimeoutFault();
    std::cout << "device activity monitor tests passed\n";
    return 0;
}
