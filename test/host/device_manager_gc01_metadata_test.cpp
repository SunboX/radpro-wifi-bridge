// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include "Arduino.h"
#include "DeviceManager.h"

namespace
{
/**
 * Asserts that the most recent command sent to the fake USB host equals @p expected.
 * @param host Fake USB CDC host that records sent commands.
 * @param expected Full command line including the trailing CRLF.
 */
void expectLastCommand(const UsbCdcHost &host, const char *expected)
{
    const auto &commands = host.sentCommands();
    assert(!commands.empty());
    assert(commands.back() == expected);
}

/** After a FNIRSI GC-01 identifies itself, the startup metadata sequence queries power, battery, time, time zone, and tube values, but never the HV frequency or duty cycle the GC-01 does not support. */
void testStartupSkipsUnsupportedHvMetadataQueries()
{
    setMillis(0);

    UsbCdcHost host;
    DeviceManager manager(host);
    manager.begin(std::vector<std::pair<uint16_t, uint16_t>>{});
    manager.start();

    host.simulateConnect();

    advanceMillis(100);
    manager.loop();

    const auto &initialCommands = host.sentCommands();
    assert(initialCommands.size() == 1);
    assert(initialCommands[0] == "GET deviceId\r\n");

    host.simulateLine("OK FNIRSI GC-01;Rad Pro 3.1/en;gc01-123456");
    expectLastCommand(host, "GET devicePower\r\n");

    host.simulateLine("OK 1");
    expectLastCommand(host, "GET deviceBatteryVoltage\r\n");

    host.simulateLine("OK 4.100");
    expectLastCommand(host, "GET deviceTime\r\n");

    host.simulateLine("OK 1700000000");
    expectLastCommand(host, "GET deviceTimeZone\r\n");

    host.simulateLine("OK 1.0");
    expectLastCommand(host, "GET tubeTime\r\n");

    host.simulateLine("OK 16000");
    expectLastCommand(host, "GET tubeSensitivity\r\n");

    host.simulateLine("OK 153.800");
    expectLastCommand(host, "GET tubeDeadTime\r\n");

    host.simulateLine("OK 0.0002420");
    expectLastCommand(host, "GET tubeDeadTimeCompensation\r\n");

    host.simulateLine("OK 0.0002500");

    for (const std::string &command : host.sentCommands())
    {
        assert(command.find("tubeHVFrequency") == std::string::npos);
        assert(command.find("tubeHVDutyCycle") == std::string::npos);
    }
}
} // namespace

/**
 * Runs the DeviceManager GC-01 metadata tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testStartupSkipsUnsupportedHvMetadataQueries();
    std::cout << "device manager GC-01 metadata tests passed\n";
    return 0;
}
