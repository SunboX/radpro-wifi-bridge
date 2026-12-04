// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <array>
#include <cstddef>
#include "DeviceManager.h"

/**
 * The MQTT state topics and Home Assistant entities the bridge publishes for
 * detector command results.
 *
 * Kept free of PubSubClient and Wi-Fi so the host tests can check which
 * results get a topic, which are retained and which entities Home Assistant
 * discovers. MqttPublisher reads these tables on the loop task.
 */
namespace MqttEntities
{
using CommandType = DeviceManager::CommandType;

/**
 * Maps a command result to its state topic leaf.
 *
 * The leaf is appended to the resolved topic base, for example
 * `stat/radpro/<deviceid>/deviceFirmware`. Leaves are part of the public MQTT
 * interface; renaming one breaks existing subscribers and Home Assistant
 * entities.
 *
 * @param type Command result type.
 * @return Static, null-terminated leaf name, or an empty string for results
 *         without a state topic (model and locale are only used in the
 *         discovery device block; Generic and unknown types). Never null.
 */
inline const char *stateLeaf(CommandType type)
{
    switch (type)
    {
    case CommandType::DeviceId:
        return "deviceId";
    case CommandType::DeviceFirmware:
        // Also reported as `sw_version` in the discovery device block. The
        // separate topic lets subscribers and automations read the version.
        return "deviceFirmware";
    case CommandType::DevicePower:
        return "devicePower";
    case CommandType::DeviceBatteryVoltage:
        return "deviceBatteryVoltage";
    case CommandType::DeviceBatteryPercent:
        return "deviceBatteryPercent";
    case CommandType::DeviceTime:
        return "deviceTime";
    case CommandType::DeviceTimeZone:
        return "deviceTimeZone";
    case CommandType::DeviceSensitivity:
        return "tubeSensitivity";
    case CommandType::TubeTime:
        return "tubeLifetime";
    case CommandType::TubePulseCount:
        return "tubePulseCount";
    case CommandType::TubeRate:
        return "tubeRate";
    case CommandType::TubeDoseRate:
        return "tubeDoseRate";
    case CommandType::TubeDeadTime:
        return "tubeDeadTime";
    case CommandType::TubeDeadTimeCompensation:
        return "tubeDeadTimeCompensation";
    case CommandType::TubeHVFrequency:
        return "tubeHvFrequency";
    case CommandType::TubeHVDutyCycle:
        return "tubeHvDutyCycle";
    case CommandType::RandomData:
        return "randomData";
    case CommandType::DataLog:
        return "dataLog";
    case CommandType::DeviceModel:
    case CommandType::DeviceLocale:
    case CommandType::Generic:
    default:
        return "";
    }
}

/**
 * Results whose last value is kept and published again with the retain flag
 * after a reconnect, a topic change or a new detector ID. Random data and data
 * log lines are events, not state, and are left out.
 */
constexpr std::array<CommandType, 16> kRetainedTypes = {
    CommandType::DeviceId,
    CommandType::DeviceFirmware,
    CommandType::DevicePower,
    CommandType::DeviceBatteryVoltage,
    CommandType::DeviceBatteryPercent,
    CommandType::DeviceTime,
    CommandType::DeviceTimeZone,
    CommandType::DeviceSensitivity,
    CommandType::TubeTime,
    CommandType::TubePulseCount,
    CommandType::TubeRate,
    CommandType::TubeDoseRate,
    CommandType::TubeDeadTime,
    CommandType::TubeDeadTimeCompensation,
    CommandType::TubeHVFrequency,
    CommandType::TubeHVDutyCycle};

/**
 * One Home Assistant discovery entity that reads a command's state topic.
 *
 * Every pointer refers to a string literal. Optional fields are null to omit
 * them from the discovery payload.
 */
struct DiscoveryEntity
{
    CommandType type;           ///< Result whose state topic the entity reads.
    const char *component;      ///< Home Assistant component, e.g. `sensor`. Not null.
    const char *objectId;       ///< Object ID within the device; part of the unique ID. Not null.
    const char *name;           ///< Entity name. Not null.
    const char *unit;           ///< Unit of measurement, or null.
    const char *deviceClass;    ///< Home Assistant device class, or null.
    const char *stateClass;     ///< Home Assistant state class, or null.
    const char *payloadOn;      ///< Binary sensor `on` payload, or null.
    const char *payloadOff;     ///< Binary sensor `off` payload, or null.
    const char *icon;           ///< Material Design icon, or null.
    const char *entityCategory; ///< `diagnostic` for metadata entities, or null.
};

/**
 * Detector entities announced after the bridge version entity, one per
 * second. Object IDs form the entities' unique IDs; changing one creates a
 * new entity in Home Assistant.
 */
constexpr std::array<DiscoveryEntity, 11> kDiscoveryEntities = {{
    {CommandType::DevicePower, "binary_sensor", "power", "Power", nullptr, "power", nullptr, "ON", "OFF", "mdi:power-plug", nullptr},
    {CommandType::DeviceBatteryVoltage, "sensor", "battery_voltage", "Battery Voltage", "V", "voltage", "measurement", nullptr, nullptr, "mdi:flash", nullptr},
    {CommandType::DeviceBatteryPercent, "sensor", "battery", "Battery", "%", "battery", "measurement", nullptr, nullptr, "mdi:battery", nullptr},
    {CommandType::TubeRate, "sensor", "tube_rate", "Tube Rate", "cpm", nullptr, "measurement", nullptr, nullptr, "mdi:chart-line", nullptr},
    {CommandType::TubeDoseRate, "sensor", "tube_dose_rate", "Dose Rate", "µSv/h", nullptr, "measurement", nullptr, nullptr, "mdi:radioactive", nullptr},
    {CommandType::TubePulseCount, "sensor", "tube_pulse_count", "Tube Pulse Count", nullptr, nullptr, "total_increasing", nullptr, nullptr, "mdi:pulse", nullptr},
    {CommandType::DeviceSensitivity, "sensor", "tube_sensitivity", "Tube Sensitivity", "cpm/µSv/h", nullptr, nullptr, nullptr, nullptr, "mdi:tune-vertical", nullptr},
    {CommandType::TubeDeadTime, "sensor", "tube_dead_time", "Tube Dead Time", "s", nullptr, nullptr, nullptr, nullptr, "mdi:timer-outline", nullptr},
    {CommandType::TubeHVFrequency, "sensor", "tube_hv_frequency", "Tube HV Frequency", "Hz", "frequency", "measurement", nullptr, nullptr, "mdi:waveform", nullptr},
    {CommandType::TubeHVDutyCycle, "sensor", "tube_hv_duty_cycle", "Tube HV Duty Cycle", nullptr, nullptr, nullptr, nullptr, nullptr, "mdi:sine-wave", nullptr},
    // Text sensor without unit or state class; Home Assistant keeps it out of
    // statistics. Shown next to "Bridge Firmware Version" under Diagnostic.
    {CommandType::DeviceFirmware, "sensor", "firmware_version", "Detector Firmware Version", nullptr, nullptr, nullptr, nullptr, nullptr, "mdi:chip", "diagnostic"}}};
} // namespace MqttEntities
