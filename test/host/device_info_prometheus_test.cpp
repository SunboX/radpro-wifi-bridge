// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "DeviceInfoPage.h"

namespace
{
using Type = DeviceManager::CommandType;

/**
 * Fails the current test case without aborting the whole program.
 * @param condition Value that must be true.
 * @param message Failure description reported by main().
 * @throws std::runtime_error When @p condition is false.
 */
void expect(bool condition, const char *message)
{
    if (!condition)
    {
        throw std::runtime_error(message);
    }
}

/**
 * Fills the store with a complete GC-01 identity and readings, including a pulse count above 32 bits.
 * @param store Store to update in place.
 */
void populate(DeviceInfoStore &store)
{
    store.setBridgeFirmware("1.15.13");
    store.update(Type::DeviceModel, "FNIRSI GC-01");
    store.update(Type::DeviceFirmware, "Rad Pro 3.1");
    store.update(Type::DeviceId, "gc01-123456");
    store.update(Type::DeviceLocale, "en");
    store.update(Type::DevicePower, "1");
    store.update(Type::DeviceBatteryVoltage, "4.100");
    store.update(Type::DeviceBatteryPercent, "92");
    store.update(Type::TubeRate, "23.0");
    store.update(Type::TubeDoseRate, "0.14954");
    store.update(Type::TubePulseCount, "4294967296");
}

/**
 * Renders the Prometheus endpoint through a fake web server and checks the HTTP status and content type.
 * @param store Store to export.
 * @return Response body.
 * @throws std::runtime_error When the status is not 200 or the content type is not text/plain.
 */
std::string scrape(DeviceInfoStore &store)
{
    WebServer server;
    WiFiManager manager{&server};
    DeviceInfoPage page(store);
    page.handlePrometheus(&manager);
    expect(server.status_ == 200, "metrics response should be HTTP 200");
    expect(server.contentType_ == "text/plain", "metrics should use the text format");
    return server.body_.c_str();
}

/** Metric names of all numeric live readings. */
const std::vector<std::string> numericNames = {
    "radpro_tube_rate", "radpro_tube_dose_rate", "radpro_tube_pulse_count",
    "radpro_battery_voltage", "radpro_battery_percent"};

/**
 * Asserts that the exposition contains no sample line for a metric.
 * @param body Prometheus text exposition.
 * @param name Metric name.
 * @throws std::runtime_error When a sample for @p name is present.
 */
void expectNoSample(const std::string &body, const std::string &name)
{
    expect(body.find("\n" + name + " ") == std::string::npos,
           "unavailable measurements must be omitted");
}

/** Before any reading arrives, radpro_info is exported but no numeric sample is. */
void testBootOmitsUnavailableReadings()
{
    DeviceInfoStore store;
    const auto body = scrape(store);
    expect(body.find("radpro_info{") != std::string::npos,
           "device info must remain available before measurements");
    for (const auto &name : numericNames)
    {
        expectNoSample(body, name);
    }
}

/** After a detector disconnect clears the live data, no numeric sample is exported. */
void testDisconnectOmitsAllLiveReadings()
{
    DeviceInfoStore store;
    populate(store);
    store.clearLiveData();
    const auto body = scrape(store);
    for (const auto &name : numericNames)
    {
        expectNoSample(body, name);
    }
}

/** Clearing the tube measurements removes their samples but keeps the battery readings. */
void testClearedMeasurementsPreserveBatteryReadings()
{
    DeviceInfoStore store;
    populate(store);
    store.clearMeasurements();
    const auto body = scrape(store);
    expectNoSample(body, "radpro_tube_rate");
    expectNoSample(body, "radpro_tube_dose_rate");
    expectNoSample(body, "radpro_tube_pulse_count");
    expect(body.find("\nradpro_battery_voltage 4.100\n") != std::string::npos,
           "clearing measurements must preserve available battery voltage");
    expect(body.find("\nradpro_battery_percent 92\n") != std::string::npos,
           "clearing measurements must preserve available battery percentage");
}

/** Each missing reading removes only its own sample. */
void testEachMissingReadingIsOmittedIndependently()
{
    const Type types[] = {Type::TubeRate, Type::TubeDoseRate, Type::TubePulseCount,
                          Type::DeviceBatteryVoltage, Type::DeviceBatteryPercent};
    for (size_t i = 0; i < numericNames.size(); ++i)
    {
        DeviceInfoStore store;
        populate(store);
        store.update(types[i], "");
        const auto body = scrape(store);
        expectNoSample(body, numericNames[i]);
        for (size_t j = 0; j < numericNames.size(); ++j)
        {
            if (i != j)
            {
                expect(body.find("\n" + numericNames[j] + " ") != std::string::npos,
                       "one missing reading must not remove another reading");
            }
        }
    }
}

/** Readings keep the detector's original text precision, the pulse count is not narrowed to 32 bits, and the body ends with a line feed. */
void testCompleteReadingsRetainPrecision()
{
    DeviceInfoStore store;
    populate(store);
    const auto body = scrape(store);
    expect(body.find("\nradpro_tube_rate 23.0\n") != std::string::npos,
           "CPM must retain its original precision");
    expect(body.find("\nradpro_tube_dose_rate 0.14954\n") != std::string::npos,
           "dose rate must retain its original precision");
    expect(body.find("\nradpro_tube_pulse_count 4294967296\n") != std::string::npos,
           "pulse count must not be narrowed to 32 bits");
    expect(!body.empty() && body.back() == '\n', "response must end in a line feed");
}

/** Real zero readings are exported rather than treated as missing. */
void testZeroReadingsRemainAvailable()
{
    DeviceInfoStore store;
    store.update(Type::TubeRate, "0");
    store.update(Type::TubeDoseRate, "0.00000");
    store.update(Type::TubePulseCount, "0");
    store.update(Type::DeviceBatteryVoltage, "0.000");
    store.update(Type::DeviceBatteryPercent, "0");
    const auto body = scrape(store);
    for (const auto &name : numericNames)
    {
        expect(body.find("\n" + name + " 0") != std::string::npos,
               "valid zero values must be exported");
    }
}

/** Every radpro_info label escapes backslashes, double quotes, and line feeds per the Prometheus text format. */
void testEveryLabelEscapesSpecialCharacters()
{
    DeviceInfoStore store;
    store.setBridgeFirmware("bridge\\\"\n");
    store.update(Type::DeviceModel, "Vendor\\\"\n GC-01");
    store.update(Type::DeviceFirmware, "firmware\\\"\n");
    store.update(Type::DeviceId, "id\\\"\n");
    store.update(Type::DeviceLocale, "locale\\\"\n");
    store.update(Type::DevicePower, "power\\\"\n");
    const auto body = scrape(store);
    const char *labels[] = {
        "manufacturer=\"Vendor\\\\\\\"\\n\"",
        "model=\"Vendor\\\\\\\"\\n GC-01\"",
        "firmware=\"firmware\\\\\\\"\\n\"",
        "bridge_firmware=\"bridge\\\\\\\"\\n\"",
        "device_id=\"id\\\\\\\"\\n\"",
        "locale=\"locale\\\\\\\"\\n\"",
        "device_power=\"power\\\\\\\"\\n\""};
    for (const auto *label : labels)
    {
        expect(body.find(label) != std::string::npos,
               "every label must escape backslashes, quotes and line feeds");
    }
}

/** UTF-8 characters in label values pass through unchanged. */
void testUtf8LabelsArePreserved()
{
    DeviceInfoStore store;
    store.update(Type::DeviceModel, "Bösean µSv");
    const auto body = scrape(store);
    expect(body.find("model=\"Bösean µSv\"") != std::string::npos,
           "UTF-8 label values must remain intact");
}

/**
 * Writes one .prom exposition per scenario so tools such as promtool can validate the real output.
 * @param directory Output directory; created if missing. Existing files with the same names are overwritten.
 */
void dumpFixtures(const std::filesystem::path &directory)
{
    std::filesystem::create_directories(directory);
    const std::vector<std::string> cases = {
        "complete", "boot", "disconnected", "cleared", "missing_dose", "zero",
        "quotes", "backslashes", "newlines", "utf8"};
    for (const auto &name : cases)
    {
        DeviceInfoStore store;
        if (name != "boot")
        {
            populate(store);
        }
        if (name == "disconnected")
        {
            store.clearLiveData();
        }
        if (name == "cleared")
        {
            store.clearMeasurements();
        }
        if (name == "missing_dose")
        {
            store.update(Type::TubeDoseRate, "");
        }
        if (name == "zero")
        {
            store.update(Type::TubeRate, "0");
        }
        if (name == "quotes")
        {
            store.update(Type::DeviceModel, "Vendor GC\"01");
        }
        if (name == "backslashes")
        {
            store.update(Type::DeviceModel, "Vendor GC\\01");
        }
        if (name == "newlines")
        {
            store.update(Type::DeviceModel, "Vendor GC\n01");
        }
        if (name == "utf8")
        {
            store.update(Type::DeviceModel, "Bösean µSv");
        }
        std::ofstream(directory / (name + ".prom")) << scrape(store);
    }
}
} // namespace

/**
 * Runs every Prometheus test case and reports each failure, or dumps the fixture files.
 * @param argc Argument count.
 * @param argv `--dump <directory>` writes the fixtures instead of running the tests.
 * @return 0 when all cases pass or the dump succeeded, 1 when any case failed.
 */
int main(int argc, char **argv)
{
    if (argc == 3 && std::string(argv[1]) == "--dump")
    {
        dumpFixtures(argv[2]);
        return 0;
    }
    const std::vector<std::pair<const char *, std::function<void()>>> tests = {
        {"boot", testBootOmitsUnavailableReadings},
        {"disconnect", testDisconnectOmitsAllLiveReadings},
        {"cleared measurements", testClearedMeasurementsPreserveBatteryReadings},
        {"independent missing readings", testEachMissingReadingIsOmittedIndependently},
        {"complete readings", testCompleteReadingsRetainPrecision},
        {"zero readings", testZeroReadingsRemainAvailable},
        {"label escaping", testEveryLabelEscapesSpecialCharacters},
        {"UTF-8 labels", testUtf8LabelsArePreserved}};
    int failures = 0;
    for (const auto &test : tests)
    {
        try
        {
            test.second();
        }
        catch (const std::exception &error)
        {
            std::cerr << "FAIL " << test.first << ": " << error.what() << '\n';
            ++failures;
        }
    }
    if (!failures)
    {
        std::cout << "device info Prometheus tests passed (8 cases)\n";
    }
    return failures ? 1 : 0;
}
