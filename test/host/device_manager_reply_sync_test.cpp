// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <vector>
#include "DeviceManager.h"

namespace
{
using Type = DeviceManager::CommandType;
/** Rad Pro `GET deviceId` reply of the simulated detector. */
constexpr const char *identity = "OK FNIRSI GC-03;Rad Pro 3.1.1/de;gc03-test";

/** One command result delivered to the DeviceManager result handler. */
struct Value
{
    Type type;
    String value;
    bool success;
};

/** DeviceManager wired to the fake USB host, started and connected, with every command result recorded. */
struct Fixture
{
    UsbCdcHost host;
    DeviceManager manager{host};
    std::vector<Value> values;

    /** Resets the clock, records results in `values`, connects the fake detector, and sends the identity query. */
    Fixture()
    {
        setMillis(0);
        manager.setCommandResultHandler([this](Type type, const String &value, bool success) {
            values.push_back({type, value, success});
        });
        manager.begin(std::vector<std::pair<uint16_t, uint16_t>>{});
        manager.start();
        host.simulateConnect();
        advanceMillis(100);
        manager.loop();
    }

    /** Answers the eight startup metadata queries that follow a successful identity reply. */
    void metadata()
    {
        for (const char *reply : {"OK 1", "OK 4.377", "OK 1793977000", "OK 1.0",
                                  "OK 16000", "OK 108.345", "OK 0.0002420", "OK 0.0002500"})
        {
            host.simulateLine(reply);
        }
    }

    /** Completes identity and metadata startup and discards the results recorded so far. */
    void initialize()
    {
        host.simulateLine(identity);
        metadata();
        values.clear();
    }

    /**
     * Asserts that the most recent command sent to the detector equals @p command.
     * @param command Full command line including the trailing CRLF.
     */
    void expectCommand(const char *command)
    {
        assert(host.sentCommands().back() == command);
    }
};

/** Before identification, numeric and malformed identity replies are ignored; only a real identity starts the metadata queries. */
void testInitialIdentityRejectsNumericAndEmptyReplies()
{
    Fixture f;
    const auto count = f.host.sentCommands().size();
    for (const char *reply : {"OK 1", "OK 33675", "OK 4.377", "OK model;", "OK model;firmware; "})
    {
        f.host.simulateLine(reply);
    }
    assert(f.host.sentCommands().size() == count && f.values.empty());
    f.host.simulateLine(identity);
    f.expectCommand("GET devicePower\r\n");
}

/**
 * After a reply timeout, queued requests wait for a fresh identity probe; late numeric replies and a
 * different detector's identity are dropped, so later telemetry lands in the right fields.
 */
void testDelayedRepliesCannotShiftTheTelemetryFields()
{
    Fixture f;
    f.initialize();
    f.manager.requestStats();
    f.expectCommand("GET devicePower\r\n");
    const auto sent = f.host.sentCommands().size();
    advanceMillis(12001);
    f.manager.loop();
    assert(f.host.sentCommands().size() == sent);
    for (int i = 0; i < 100; ++i)
    {
        f.manager.requestStats();
    }
    f.manager.requestRandomData();
    f.manager.requestDataLog("0 10");
    f.host.simulateLine("OK 1"); // expired power response during the quiet period
    advanceMillis(250);
    f.manager.loop();
    assert(f.host.sentCommands().size() == sent + 1); // one identity probe, no numeric query
    f.expectCommand("GET deviceId\r\n");
    const auto accepted = f.values.size();
    for (const char *reply : {"OK 1", "OK 33675", "OK 19.227", "OK 4.377", "ERROR",
                              "OK FNIRSI GC-03;Rad Pro 3.1.1/de;another-detector"})
    {
        f.host.simulateLine(reply);
    }
    assert(f.values.size() == accepted);
    f.host.simulateLine(identity);
    f.expectCommand("GET devicePower\r\n");
    f.metadata();
    f.values.clear();
    f.manager.requestStats();
    for (const char *reply : {"OK 1", "OK 33675", "OK 19.227", "OK 4.377"})
    {
        f.host.simulateLine(reply);
    }
    bool rate = false, battery = false;
    for (const auto &v : f.values)
    {
        if (v.type == Type::TubeRate)
        {
            assert(v.value == "19.227");
            rate = true;
        }
        if (v.type == Type::DeviceBatteryVoltage)
        {
            assert(v.value == "4.377");
            battery = true;
        }
        if (v.type == Type::TubeDoseRate)
        {
            assert(v.value.toFloat() < 1.0f);
        }
    }
    assert(rate && battery);
}

/**
 * A late tube rate reply arriving during the identity probe is not taken as battery voltage; a silent
 * detector triggers exactly one USB restart request, and reconnecting starts identification again.
 */
void testRateTimeoutDoesNotConsumeAnOldRateAsBatteryVoltage()
{
    Fixture f;
    f.initialize();
    f.manager.requestStats();
    f.host.simulateLine("OK 1");
    f.host.simulateLine("OK 33675");
    f.expectCommand("GET tubeRate\r\n");
    f.values.clear();
    advanceMillis(12001);
    f.manager.loop();
    advanceMillis(250);
    f.manager.loop();
    f.expectCommand("GET deviceId\r\n");
    f.host.simulateLine("OK 19.227");
    for (const auto &v : f.values)
    {
        assert(!v.success);
    }
    advanceMillis(12001);
    f.manager.loop();
    assert(f.host.restartRequests() == 1);
    f.manager.loop();
    assert(f.host.restartRequests() == 1);
    f.host.simulateDisconnect();
    f.host.simulateConnect();
    advanceMillis(100);
    f.manager.loop();
    f.expectCommand("GET deviceId\r\n");
    f.host.simulateLine(identity);
    f.expectCommand("GET devicePower\r\n");
}

/** When the USB host refuses to schedule a restart, the manager retries the identity query instead of stalling. */
void testIdentityRetryWhenRestartCannotBeScheduled()
{
    Fixture f;
    f.host.rejectRestart();
    advanceMillis(12001);
    f.manager.loop();
    assert(f.host.restartRequests() == 1);
    const auto sent = f.host.sentCommands().size();
    advanceMillis(250);
    f.manager.loop();
    assert(f.host.sentCommands().size() == sent + 1);
    f.expectCommand("GET deviceId\r\n");
    f.host.simulateLine(identity);
    f.expectCommand("GET devicePower\r\n");
}

/** A genuinely high tube rate that equals the pulse count is still published as a high dose rate. */
void testGenuineHighRateIsPreserved()
{
    Fixture f;
    f.initialize();
    f.manager.requestStats();
    for (const char *reply : {"OK 1", "OK 33675", "OK 33675", "OK 4.377"})
    {
        f.host.simulateLine(reply);
    }
    bool high = false;
    for (const auto &v : f.values)
    {
        if (v.type == Type::TubeDoseRate)
        {
            assert(v.value.toFloat() > 310.0f);
            high = true;
        }
    }
    assert(high);
}

/**
 * A command the USB host failed to send is retried in order from loop(); unsolicited replies are ignored
 * meanwhile, and no USB restart is requested.
 */
void testUnsentCommandRetriesInOrderWithoutWaitingForAReply()
{
    Fixture f;
    f.initialize();
    f.manager.requestStats();
    f.expectCommand("GET devicePower\r\n");
    f.host.rejectNextSend();
    f.host.simulateLine("OK 1"); // The callback cannot enqueue the next query yet.
    const auto sent = f.host.sentCommands().size();
    const auto accepted = f.values.size();
    f.host.simulateLine("OK 42");
    f.manager.requestStats();
    assert(f.values.size() == accepted && f.host.sentCommands().size() == sent);
    advanceMillis(50);
    f.manager.loop();
    f.expectCommand("GET tubePulseCount\r\n");
    assert(f.host.sentCommands().size() == sent + 1);
    f.host.simulateLine("OK 123");
    f.expectCommand("GET tubeRate\r\n");
    assert(f.host.restartRequests() == 0);
}
} // namespace

/**
 * Runs the DeviceManager USB reply synchronization tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testInitialIdentityRejectsNumericAndEmptyReplies();
    testDelayedRepliesCannotShiftTheTelemetryFields();
    testRateTimeoutDoesNotConsumeAnOldRateAsBatteryVoltage();
    testIdentityRetryWhenRestartCannotBeScheduled();
    testGenuineHighRateIsPreserved();
    testUnsentCommandRetriesInOrderWithoutWaitingForAReply();
    std::cout << "USB reply synchronization tests passed\n";
}
