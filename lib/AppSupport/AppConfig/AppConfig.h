/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <Preferences.h>

/** Lower bound for the detector read interval (ms); smaller stored values are raised. */
constexpr uint32_t kMinReadIntervalMs = 500;
constexpr uint32_t kDefaultUsbRecoveryTimeoutSeconds = 300;
constexpr uint32_t kMinUsbRecoveryTimeoutSeconds = 60;
constexpr uint32_t kMaxUsbRecoveryTimeoutSeconds = 3600;
// Maximum portal field lengths (characters).
constexpr size_t kDeviceNameParamLen = 32;
constexpr size_t kMqttHostParamLen = 64;
constexpr size_t kMqttClientParamLen = 48;
constexpr size_t kMqttUserParamLen = 48;
constexpr size_t kMqttPassParamLen = 64;
constexpr size_t kMqttTopicParamLen = 64;
constexpr size_t kMqttFullTopicParamLen = 64;
constexpr size_t kReadIntervalParamLen = 12;
constexpr size_t kMqttPortParamLen = 6;
constexpr size_t kOsemBoxIdLen = 64;
constexpr size_t kOsemApiKeyLen = 80;
constexpr size_t kOsemSensorIdLen = 64;
constexpr size_t kRadmonUserLen = 48;
constexpr size_t kRadmonPasswordLen = 48;
constexpr size_t kOpenRadiationDeviceIdLen = 64;
constexpr size_t kOpenRadiationApiKeyLen = 96;
constexpr size_t kOpenRadiationUserIdLen = 64;
constexpr size_t kOpenRadiationUserPasswordLen = 96;
constexpr size_t kSafecastUrlLen = 128;
constexpr size_t kSafecastApiKeyLen = 128;
constexpr size_t kSafecastDeviceIdLen = 32;
constexpr size_t kSafecastCoordinateLen = 24;
constexpr size_t kSafecastHeightLen = 16;
constexpr size_t kSafecastLocationNameLen = 80;
constexpr uint32_t kMinSafecastUploadIntervalSeconds = 60;
constexpr uint32_t kDefaultSafecastUploadIntervalSeconds = 300;

/**
 * User configuration edited in the portal and persisted by AppConfigStore in
 * the Preferences (NVS) namespace "radprocfg". Member initializers are the
 * factory defaults. Owned by main.cpp and accessed on the Arduino loop task.
 */
struct AppConfig
{
    String deviceName = "RadPro WiFi Bridge";
    bool mqttEnabled = false;
    String mqttHost;
    uint16_t mqttPort = 1883;
    String mqttClient = "radpro-bridge";
    String mqttUser;
    String mqttPassword;
    String mqttTopic = "radpro/%deviceid%";
    String mqttFullTopic = "%prefix%/%topic%/";
    uint32_t readIntervalMs = 1000;
    uint32_t usbRecoveryTimeoutSeconds = kDefaultUsbRecoveryTimeoutSeconds;
    bool openSenseMapEnabled = false;
    String openSenseBoxId;
    String openSenseApiKey;
    String openSenseTubeRateSensorId;
    String openSenseDoseRateSensorId;
    bool gmcMapEnabled = false;
    String gmcMapAccountId;
    String gmcMapDeviceId;
    bool radmonEnabled = false;
    String radmonUser;
    String radmonPassword;
    bool openRadiationEnabled = false;
    String openRadiationDeviceId;
    String openRadiationApiKey;
    String openRadiationUserId;
    String openRadiationUserPassword;
    String openRadiationMeasurementEnvironment;
    float openRadiationMeasurementHeight = 0.0f;
    float openRadiationLatitude = 0.0f;
    float openRadiationLongitude = 0.0f;
    float openRadiationAltitude = 0.0f;
    float openRadiationAccuracy = 0.0f;
    bool safecastEnabled = false;
    String safecastApiBaseUrl = "https://api.safecast.org";
    bool safecastUseTestApi = false;
    String safecastCustomApiBaseUrl;
    String safecastApiKey;
    String safecastDeviceId;
    String safecastLatitude;
    String safecastLongitude;
    String safecastHeightCm;
    String safecastLocationName;
    String safecastUnit = "cpm";
    uint32_t safecastUploadIntervalSeconds = kDefaultSafecastUploadIntervalSeconds;
    bool safecastDebug = false;
};

/**
 * Assigns the trimmed @p value to @p target if it differs.
 *
 * @param target Field to update in place.
 * @param value  New text; null is treated as an empty string.
 * @return True when @p target changed.
 */
inline bool UpdateStringIfChanged(String &target, const char *value)
{
    String trimmed = value ? String(value) : String();
    trimmed.trim();
    if (trimmed == target)
    {
        return false;
    }
    target = trimmed;
    return true;
}

/**
 * Loads and saves AppConfig in the Preferences (NVS) namespace "radprocfg".
 * Used from the Arduino loop task; blocking time is that of the NVS flash
 * operations.
 */
class AppConfigStore
{
public:
    /** Creates the store with no pending save request. */
    AppConfigStore();

    /**
     * Reads all keys present in NVS into @p cfg, keeping the current value for
     * missing keys. Trims most text fields (not passwords), replaces an
     * out-of-range USB recovery timeout with the default, raises the read
     * interval to kMinReadIntervalMs, and restores defaults for an empty
     * Safecast URL or unit and a too-short Safecast interval.
     *
     * @param cfg Configuration to update in place.
     * @return False if the NVS namespace could not be opened (e.g. never
     *         written); @p cfg is then unchanged.
     */
    bool load(AppConfig &cfg);

    /**
     * Writes every field of @p cfg to NVS.
     *
     * @param cfg Configuration to persist.
     * @return False if the NVS namespace could not be opened. Individual write
     *         failures are not detected.
     */
    bool save(const AppConfig &cfg);

    /** Marks that a save is pending; picked up by consumeSaveRequest(). */
    void requestSave();

    /**
     * Returns and clears the pending-save flag. Polled by WiFiPortalService.
     *
     * @return True if requestSave() was called since the last call.
     */
    bool consumeSaveRequest();

private:
    Preferences prefs_;
    volatile bool saveRequested_;
};
