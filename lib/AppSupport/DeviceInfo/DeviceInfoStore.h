/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include "DeviceManager.h"
#include <freertos/FreeRTOS.h>

/**
 * Copy of the detector information at one point in time. String fields hold the
 * raw reply text and are empty when unknown.
 */
struct DeviceInfoSnapshot
{
    String manufacturer;
    String model;
    String firmware;
    String bridgeFirmware;
    String deviceId;
    String locale;
    String devicePower;
    String batteryVoltage;
    String batteryPercent;
    String tubeRate;
    String tubeDoseRate;
    String tubePulseCount;
    unsigned long measurementAgeMs = 0; ///< Age of the newest measurement (ms); 0 when none.
};

/**
 * Latest detector identity, telemetry and measurements for the portal,
 * Prometheus export and publishers. Kept in RAM only. All accessors take a
 * portMUX spinlock, so they may be called from the USB CDC task (DeviceManager
 * result handler) and the Arduino loop task concurrently.
 */
class DeviceInfoStore
{
public:
    /** Starts with manufacturer "RadPro" and bridge firmware "unknown". */
    DeviceInfoStore();

    /**
     * Stores one DeviceManager result. Measurement types (TubePulseCount,
     * TubeRate, TubeDoseRate) also refresh the measurement timestamp; a model
     * also updates the manufacturer. Other types are ignored.
     *
     * @param type  Result type.
     * @param value Reply payload; copied.
     */
    void update(DeviceManager::CommandType type, const String &value);

    /**
     * @param version Bridge firmware version string; copied.
     */
    void setBridgeFirmware(const String &version);

    /** Clears tube rate, dose rate, pulse count and the measurement timestamp. */
    void clearMeasurements();

    /**
     * Clears all live values (power, battery, measurements) while keeping the
     * identity, e.g. after a USB disconnect or a detector update.
     */
    void clearLiveData();

    /**
     * @return Consistent copy of all fields, with the measurement age computed
     *         from `millis()` (wraparound-safe).
     */
    DeviceInfoSnapshot snapshot() const;

    /**
     * Serializes a snapshot for the portal route `/device.json`. Empty live values and a
     * zero measurement age are emitted as JSON null.
     *
     * @return JSON object text.
     */
    String toJson() const;

private:
    /**
     * Sets the manufacturer to the first word of @p model (or the whole model
     * when it has no space). Caller must hold `mux_`.
     *
     * @param model Detector model string; empty leaves the manufacturer unchanged.
     */
    void setManufacturerFromModel(const String &model);

    mutable portMUX_TYPE mux_;
    String manufacturer_;
    String model_;
    String firmware_;
    String bridgeFirmware_;
    String deviceId_;
    String locale_;
    String devicePower_;
    String batteryVoltage_;
    String batteryPercent_;
    String tubeRate_;
    String tubeDoseRate_;
    String tubePulseCount_;
    unsigned long measurementUpdatedMs_ = 0;
};
