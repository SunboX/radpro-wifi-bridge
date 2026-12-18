// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <Arduino.h>
#include "UsbCdcHost.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_attr.h"
#include "esp_ota_ops.h"
#if defined(__has_include)
#if __has_include(<esp_app_desc.h>)
#include <esp_app_desc.h>
#define HAS_ESP_APP_DESC 1
#endif
#endif
#include <cstring>
#include <utility>
#include <vector>
#include <WiFi.h>
#include <LittleFS.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "DeviceManager.h"
#include "AppConfig/AppConfig.h"
#include "ConfigPortal/WiFiPortalService.h"
#include "Network/WiFiOutageRecorder.h"
#include "Led/LedController.h"
#include "Mqtt/MqttPublisher.h"
#include "OpenSenseMap/OpenSenseMapPublisher.h"
#include "GmcMap/GmcMapPublisher.h"
#include "Radmon/RadmonPublisher.h"
#include "OpenRadiation/OpenRadiationPublisher.h"
#include "Safecast/SafecastPublisher.h"
#include "BridgeDiagnostics.h"
#include "PeripheralStarter.h"
#include "Time/TimeSync.h"
#include "DeviceHealth/DeviceActivityMonitor.h"
#include "DeviceHealth/UsbRecoveryWatchdog.h"
#include "DeviceInfo/DeviceInfoStore.h"
#include "Ota/OtaUpdateService.h"
#include "FileSystem/BridgeFileSystem.h"
#include "Logging/DebugLogStream.h"
#include "Logging/BridgePanicRecorder.h"
#include "Publishing/PublisherHealth.h"
#include "Runtime/CooperativePump.h"
#include "Runtime/StallRecorder.h"
#include "Network/BridgeDnsResolver.h"
#include "UsbRecoveryPolicy.h"
#include "RadProUpdate/RadProUpdateService.h"

#ifndef BRIDGE_FIRMWARE_VERSION
#define BRIDGE_FIRMWARE_VERSION "0.0.0"
#endif

// =========================
// Board / LED definitions
// =========================
#ifndef RGB_BUILTIN
#define RGB_BUILTIN 48 // ESP32-S3 DevKitC-1 onboard WS2812 pin
#endif

// Prefer the CP210x/UART "second USB port" for debug when USB-CDC is on
#if defined(ARDUINO_USB_CDC_ON_BOOT) && (ARDUINO_USB_CDC_ON_BOOT == 1)
#define DBG_SERIAL Serial0
#else
#define DBG_SERIAL Serial
#endif

static DebugLogStream debugSerial(DBG_SERIAL);
#define DBG debugSerial

// =========================
// Startup configuration
// =========================
#define INITIAL_STARTUP_DELAY_MS 0
#define ALLOW_EARLY_START true

// Program state
static bool isRunning = false;
static unsigned long startupDelayMs = INITIAL_STARTUP_DELAY_MS;
static unsigned long startupStartTime = 0;
// Forward declarations
static void handleStartupLogic();
static void runMainLogic();
static void serviceDetector();
static void serviceDuringDnsWait();
static void serviceCooperativeTasksDuringNetworkWait();
static const char *ledModeName(LedMode mode);
static const char *deviceActivityFaultName(DeviceActivityFault fault);
static void updateDeviceErrorState();
static void handleDeviceActivityTransition(DeviceActivityFault previousFault, DeviceActivityFault currentFault);
static void clearPendingMeasurementPublishers();

// =========================
// USB Host wrapper
// =========================
static UsbCdcHost usb;
static DeviceManager device_manager(usb);
static const std::vector<std::pair<uint16_t, uint16_t>> kSupportedUsbVidPid = {
    {0x1A86, 0x7523}, // CH340/341 (Bosean FS-600)
    {0x1A86, 0x7522}, // Alternate CH340 PID sometimes reported
    {0x1A86, 0x5523}, // CH341 variant
    {0x1A86, 0x55D4}, // CH9102F (Fnirsi GC01)
    {0x1A86, 0x55D3}  // CH9102X (Fnirsi GC01 alt)
};

static LedController ledController;
static BridgeDiagnostics diagnostics(DBG, ledController);
static DeviceInfoStore deviceInfoStore;
static RadProUpdateService radProUpdater(usb, device_manager, deviceInfoStore);
static bool lastDeviceReadyLogged = false;

static AppConfig appConfig;
static AppConfigStore configStore;
static PublisherHealth openSenseMapHealth;
static PublisherHealth gmcMapHealth;
static PublisherHealth radmonHealth;
static PublisherHealth openRadiationHealth;
static PublisherHealth safecastHealth;
static WiFiPortalService portalService(appConfig, configStore, deviceInfoStore, DBG, ledController, openSenseMapHealth, gmcMapHealth, radmonHealth, openRadiationHealth, safecastHealth);
static MqttPublisher mqttPublisher(appConfig, DBG, ledController);
static OpenSenseMapPublisher openSenseMapPublisher(appConfig, DBG, BRIDGE_FIRMWARE_VERSION, openSenseMapHealth);
static GmcMapPublisher gmcMapPublisher(appConfig, DBG, BRIDGE_FIRMWARE_VERSION, gmcMapHealth);
static RadmonPublisher radmonPublisher(appConfig, DBG, BRIDGE_FIRMWARE_VERSION, radmonHealth);
static OpenRadiationPublisher openRadiationPublisher(appConfig, deviceInfoStore, DBG, BRIDGE_FIRMWARE_VERSION, openRadiationHealth);
static SafecastPublisher safecastPublisher(appConfig, DBG, BRIDGE_FIRMWARE_VERSION, safecastHealth);
static TimeSync timeSync(DBG);
static bool deviceReady = false;
static bool deviceError = false;
static bool commandError = false;
static bool mqttError = false;
static bool updateInProgress = false;
static unsigned long usbDisconnectedSinceMs = 0;
static unsigned long lastUsbRestartAttemptMs = 0;
static PeripheralStarter peripheralStarter(device_manager, usb, mqttPublisher, openSenseMapPublisher, gmcMapPublisher, radmonPublisher, ledController, DBG, ALLOW_EARLY_START, BRIDGE_FIRMWARE_VERSION);
static LedMode lastLoggedMode = LedMode::Booting;
static DeviceActivityMonitor deviceActivityMonitor;
static UsbRecoveryWatchdog usbRecoveryWatchdog;
using StallStage = StallRecorder::Stage;
// ASCII "USBW". RTC_NOINIT memory survives ESP.restart(), so setup() can tell a
// USB recovery watchdog restart apart from other software resets.
static constexpr uint32_t kUsbRecoveryResetMarker = 0x55534257;
RTC_NOINIT_ATTR static uint32_t usbRecoveryResetMarker;

// =========================
// Arduino setup / loop
// =========================
/**
 * Arduino setup, called once on the ESP-IDF main task by app_main(). Mounts
 * LittleFS, logs partition and reset information, loads the configuration from
 * Preferences (NVS namespace "radprocfg"; read only, defaults kept on failure),
 * wires the DeviceManager, portal, OTA and MQTT callbacks, and connects Wi-Fi.
 *
 * Blocks while WiFiPortalService::connect() tries the stored network and, if
 * that fails, while the configuration portal runs; the wait is bounded by the
 * portal's own timeouts.
 */
void setup()
{
    // Bring up both Serial endpoints to be safe
    Serial.begin(115200);
    DBG.begin(115200);
    BridgePanicRecorder::begin(DBG);
    delay(300);

    // Confirm current app as valid to cancel any pending rollback.
    esp_ota_mark_app_valid_cancel_rollback();

    DBG.println("Initializing RadPro WiFi Bridge…");

    if (!BridgeFileSystem::mount(DBG, "setup-initial", true))
    {
        DBG.println("[LittleFS] Initial mount failed; portal assets unavailable.");
    }
    else
    {
        DBG.print("[LittleFS] Portal menu present: ");
        DBG.println(LittleFS.exists("/portal/menu.html") ? "yes" : "no");
        DBG.print("[LittleFS] MQTT page present: ");
        DBG.println(LittleFS.exists("/portal/mqtt.html") ? "yes" : "no");
    }

    deviceInfoStore.setBridgeFirmware(BRIDGE_FIRMWARE_VERSION);
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *boot = esp_ota_get_boot_partition();
    if (running && boot)
    {
        DBG.print("Partition (running): label=");
        DBG.print(running->label);
        DBG.print(" addr=0x");
        DBG.print(running->address, HEX);
        DBG.print(" size=");
        DBG.println(running->size);

        DBG.print("Partition (boot): label=");
        DBG.print(boot->label);
        DBG.print(" addr=0x");
        DBG.print(boot->address, HEX);
        DBG.print(" size=");
        DBG.println(boot->size);
    }
#ifdef HAS_ESP_APP_DESC
    if (const esp_app_desc_t *desc = esp_app_get_description())
    {
        DBG.print("App description: ");
        DBG.print(desc->project_name);
        DBG.print(" v");
        DBG.print(desc->version);
        DBG.print(" built ");
        DBG.print(desc->date);
        DBG.print(" ");
        DBG.println(desc->time);
    }
#endif

    esp_reset_reason_t resetReason = esp_reset_reason();
    DBG.print("ESP reset reason: ");
    DBG.println(static_cast<int>(resetReason));
    if (resetReason == ESP_RST_SW && usbRecoveryResetMarker == kUsbRecoveryResetMarker)
    {
        DBG.println("Previous restart: USB recovery watchdog (detector stopped responding).");
    }
    usbRecoveryResetMarker = 0;
    if (resetReason == ESP_RST_BROWNOUT)
    {
        ledController.activateFault(FaultCode::PowerBrownout);
    }
    else if (resetReason == ESP_RST_TASK_WDT || resetReason == ESP_RST_WDT)
    {
        ledController.activateFault(FaultCode::WatchdogReset);
    }

    // Restore the Wi-Fi outage history before Wi-Fi starts. An outage still open in NVS means the previous
    // boot ended (reset or power loss) while the station was offline; log it because the RAM log is gone.
    {
        WiFiOutage::Record interrupted{};
        if (WiFiOutageRecorder::begin(BridgePanicRecorder::currentBootId(), interrupted))
        {
            char summary[WiFiOutage::kSummaryBufferSize];
            WiFiOutage::formatSummary(interrupted, summary, sizeof(summary));
            DBG.print("Previous boot ended during a Wi-Fi outage, last saved ");
            DBG.println(summary);
        }
    }

    ledController.begin();
    ledController.setMode(LedMode::Booting);
    ledController.update();

    diagnostics.initialize();
    if (BridgeDnsResolver::begin(serviceDuringDnsWait))
    {
        DBG.println("Thread-safe DNS resolver active (15000 ms caller deadline).");
    }
    else
    {
        DBG.println("DNS resolver unavailable: worker allocation failed.");
    }
    CooperativePump::setCallback(serviceCooperativeTasksDuringNetworkWait);

    // Record start time for non-blocking startup delay
    startupStartTime = millis();

    device_manager.setLineHandler([&](const String &line) { diagnostics.handleLine(line); });
    device_manager.setRawHandler([&](const uint8_t *data, size_t len) { diagnostics.handleRaw(data, len); });
    usb.setDebugSink(&DBG);
    /*
     * Command result handler: (type, value, success). DeviceManager calls it
     * with its state mutex held, from the USB CDC callback task for parsed
     * replies and from the Arduino loop task for timeouts and errors. `value`
     * is the parsed reply payload (empty on failure). Updates fault/LED state,
     * the USB recovery watchdog, DeviceInfoStore and all publishers.
     */
    device_manager.setCommandResultHandler([&](DeviceManager::CommandType type, const String &value, bool success) {
        bool transient = (type == DeviceManager::CommandType::TubePulseCount ||
                          type == DeviceManager::CommandType::TubeRate ||
                          type == DeviceManager::CommandType::DevicePower ||
                          type == DeviceManager::CommandType::DeviceBatteryVoltage ||
                          type == DeviceManager::CommandType::DeviceBatteryPercent ||
                          (type == DeviceManager::CommandType::DeviceId && !deviceReady));
        if (!success)
        {
            DeviceActivityFault previousActivityFault = deviceActivityMonitor.fault();
            DeviceActivityFault currentActivityFault = deviceActivityMonitor.onCommandResult(type, value, false, millis());
            handleDeviceActivityTransition(previousActivityFault, currentActivityFault);
            if (!transient)
            {
                DBG.print("Device command failed: ");
                DBG.print(DeviceManager::commandTypeName(type));
                DBG.print(" (");
                DBG.print(static_cast<int>(type));
                DBG.println(")");
                commandError = true;
                if (type == DeviceManager::CommandType::DeviceId)
                {
                    deviceReady = false;
                    DBG.println("DeviceReady cleared after DeviceId failure.");
                }
                ledController.triggerPulse(LedPulse::MqttFailure, 250);
                if (type == DeviceManager::CommandType::DeviceId)
                {
                    ledController.activateFault(FaultCode::DeviceIdTimeout);
                }
                else
                {
                    ledController.activateFault(FaultCode::CommandTimeout);
                }
            }
            updateDeviceErrorState();
            return;
        }

        const bool telemetryResponse = type == DeviceManager::CommandType::DevicePower ||
                                       type == DeviceManager::CommandType::DeviceBatteryVoltage ||
                                       type == DeviceManager::CommandType::TubePulseCount ||
                                       type == DeviceManager::CommandType::TubeRate;
        if (telemetryResponse && !updateInProgress && !radProUpdater.ownsUsb())
        {
            StallRecorder::receivedTelemetry();
            if (appConfig.usbRecoveryTimeoutSeconds && usbRecoveryWatchdog.recordResponse(millis()))
            {
                DBG.println("USB recovery watchdog armed after detector telemetry response.");
            }
        }
        commandError = false;
        DeviceActivityFault previousActivityFault = deviceActivityMonitor.fault();
        DeviceActivityFault currentActivityFault = deviceActivityMonitor.onCommandResult(type, value, true, millis());
        handleDeviceActivityTransition(previousActivityFault, currentActivityFault);
        updateDeviceErrorState();

        if (type == DeviceManager::CommandType::DeviceId)
        {
            deviceReady = value.length() > 0;
            if (deviceReady)
            {
                ledController.clearFault(FaultCode::DeviceIdTimeout);
                if (!lastDeviceReadyLogged)
                {
                    DBG.println("DeviceReady set after DeviceId response.");
                }
            }
        }

        if (type == DeviceManager::CommandType::DeviceSensitivity)
        {
            float sens = value.toFloat();
            if (sens > 0.0f)
            {
                ledController.clearFault(FaultCode::MissingSensitivity);
            }
            else
            {
                ledController.activateFault(FaultCode::MissingSensitivity);
            }
        }

        if (type == DeviceManager::CommandType::TubeDoseRate)
        {
            if (!device_manager.hasSensitivity())
            {
                ledController.activateFault(FaultCode::MissingSensitivity);
            }
            else
            {
                ledController.clearFault(FaultCode::MissingSensitivity);
            }
        }

        ledController.clearFault(FaultCode::CommandTimeout);

        const bool suppressTelemetry = deviceActivityMonitor.shouldSuppressTelemetry(type);
        if (!suppressTelemetry)
        {
            deviceInfoStore.update(type, value);
            mqttPublisher.onCommandResult(type, value);
            openSenseMapPublisher.onCommandResult(type, value);
            gmcMapPublisher.onCommandResult(type, value);
            radmonPublisher.onCommandResult(type, value);
            openRadiationPublisher.onCommandResult(type, value);
            safecastPublisher.onCommandResult(type, value);
        }
    });

    if (!configStore.load(appConfig))
    {
        DBG.println("Preferences read failed; keeping defaults.");
        ledController.activateFault(FaultCode::NvsLoadFailure);
    }
    else
    {
        ledController.clearFault(FaultCode::NvsLoadFailure);
    }

    portalService.setRadProUpdater(radProUpdater);
    portalService.begin();
    portalService.setSafecastPublisher(safecastPublisher);
    openRadiationPublisher.begin();
    safecastPublisher.begin();
    // Runs on the Arduino loop task when the portal accepts a bridge OTA upload:
    // stops detector polling and pauses all publishers until the reboot.
    portalService.setOtaStartCallback([&]()
    {
        StallRecorder::setPolling(false, appConfig.readIntervalMs, WiFi.status() == WL_CONNECTED);
        OtaUpdateService::EnterUpdateMode(device_manager, usb, mqttPublisher, openSenseMapPublisher,
                                        gmcMapPublisher, radmonPublisher, safecastPublisher, updateInProgress);
    });
    timeSync.loop(WiFi.status() == WL_CONNECTED);
    peripheralStarter.startIfNeeded(WiFi.status() == WL_CONNECTED, timeSync.synced(), kSupportedUsbVidPid);
    // Called by MqttPublisher after each publish attempt (success = broker accepted it).
    mqttPublisher.setPublishCallback([&](bool success)
                                     {
        if (success)
        {
            mqttError = false;
            ledController.triggerPulse(LedPulse::MqttSuccess, 150);
            ledController.clearFault(FaultCode::MqttConnectionReset);
        }
        else
        {
            mqttError = false;
        } });

    WiFi.mode(WIFI_STA);
    WiFi.setHostname(appConfig.deviceName.c_str());

    if (!portalService.connect(false))
    {
        DBG.println("Auto-connect or portal timed out; starting configuration portal.");
        portalService.connect(true);
    }
    timeSync.loop(WiFi.status() == WL_CONNECTED);
    mqttPublisher.updateConfig();
    openSenseMapPublisher.updateConfig();
    gmcMapPublisher.updateConfig();
    radmonPublisher.updateConfig();
    openRadiationPublisher.updateConfig();
    safecastPublisher.updateConfig();
    portalService.maintain();
    diagnostics.updateLedStatus(isRunning, deviceError, mqttError, deviceReady);
    LedMode currentMode = ledController.currentModeForDebug();
    if (currentMode != lastLoggedMode)
    {
        DBG.print("LED mode -> ");
        DBG.println(ledModeName(currentMode));
        lastLoggedMode = currentMode;
    }
    ledController.update();
    if (!StallRecorder::begin(usb, device_manager, BridgePanicRecorder::currentBootId()))
    {
        DBG.println("Stall capture task could not start.");
    }
}

/**
 * Arduino loop, called repeatedly on the ESP-IDF main task. Services the Rad Pro
 * updater, time sync, USB start-up, detector polling, the portal and all
 * publishers, then evaluates USB disconnect recovery and the USB recovery
 * watchdog. May call ESP.restart() (after a 100 ms log flush delay) when the
 * watchdog decides the detector stopped responding. Ends with a 5 ms delay.
 */
void loop()
{
    StallRecorder::enter(StallStage::Update);
    radProUpdater.poll();
    bool detectorUpdating = radProUpdater.ownsUsb();
    const bool wifiConnected = WiFi.status() == WL_CONNECTED;
    StallRecorder::setPolling(isRunning && !updateInProgress && !detectorUpdating,
                              appConfig.readIntervalMs, wifiConnected);
    if (updateInProgress || detectorUpdating)
    {
        usbRecoveryWatchdog.reset();
    }
    StallRecorder::enter(StallStage::TimeSync);
    timeSync.loop(wifiConnected);
    StallRecorder::enter(StallStage::UsbStart);
    peripheralStarter.startIfNeeded(wifiConnected, timeSync.synced(), kSupportedUsbVidPid);

    static bool wasDetectorUpdating = false;
    if (detectorUpdating && !wasDetectorUpdating)
    {
        deviceActivityMonitor.reset();
        deviceInfoStore.clearLiveData();
        clearPendingMeasurementPublishers();
        safecastPublisher.clearPendingData();
        deviceReady = false;
        commandError = false;
    }
    wasDetectorUpdating = detectorUpdating;
    if (!isRunning)
    {
        handleStartupLogic();
    }
    serviceDetector();
    StallRecorder::enter(StallStage::Settings);
    portalService.syncIfRequested();
    StallRecorder::enter(StallStage::Wifi);
    portalService.maintain();
    StallRecorder::enter(StallStage::Http);
    portalService.process();
    detectorUpdating = radProUpdater.ownsUsb();
    if (!updateInProgress && !detectorUpdating && peripheralStarter.started())
    {
        StallRecorder::enter(StallStage::Mqtt);
        mqttPublisher.updateConfig();
        mqttPublisher.loop();
        StallRecorder::enter(StallStage::OpenSenseMap);
        openSenseMapPublisher.updateConfig();
        openSenseMapPublisher.loop();
        StallRecorder::enter(StallStage::GmcMap);
        gmcMapPublisher.updateConfig();
        gmcMapPublisher.loop();
        StallRecorder::enter(StallStage::Radmon);
        radmonPublisher.updateConfig();
        radmonPublisher.loop();
        StallRecorder::enter(StallStage::OpenRadiation);
        openRadiationPublisher.updateConfig();
        openRadiationPublisher.loop();
        StallRecorder::enter(StallStage::Safecast);
        safecastPublisher.updateConfig();
        safecastPublisher.loop();
    }

    StallRecorder::enter(StallStage::Recovery);
    const bool usbConnected = usb.isConnected();
    if (!usbConnected)
    {
        const unsigned long now = millis();
        if (usbDisconnectedSinceMs == 0)
        {
            usbDisconnectedSinceMs = now;
            DeviceActivityFault previousActivityFault = deviceActivityMonitor.fault();
            deviceActivityMonitor.reset();
            handleDeviceActivityTransition(previousActivityFault, deviceActivityMonitor.fault());
            commandError = false;
            updateDeviceErrorState();
            deviceInfoStore.clearLiveData();
            mqttPublisher.detectorDetached();
            openSenseMapPublisher.clearPendingData();
            gmcMapPublisher.clearPendingData();
            radmonPublisher.clearPendingData();
            openRadiationPublisher.clearPendingData();
            safecastPublisher.clearPendingData();
        }

        if (deviceReady)
        {
            DBG.println("DeviceReady cleared: USB disconnected.");
        }
        deviceReady = false;
        lastDeviceReadyLogged = false;

        if (!updateInProgress && !detectorUpdating &&
            peripheralStarter.started() &&
            wifiConnected &&
            UsbRecoveryPolicy::shouldRestart(now,
                                             usbDisconnectedSinceMs,
                                             lastUsbRestartAttemptMs,
                                             usb.hasObservedDevice(),
                                             usb.restartRunsInBackground(),
                                             usb.observationReadyAtMs()))
        {
            DBG.println("USB disconnected too long; restarting USB host.");
            lastUsbRestartAttemptMs = now;
            if (!usb.requestRestart())
            {
                DBG.println("USB host restart request failed.");
            }
            usbDisconnectedSinceMs = millis();
        }
    }
    else if (deviceReady)
    {
        usbDisconnectedSinceMs = 0;
        lastDeviceReadyLogged = true;
    }
    else
    {
        usbDisconnectedSinceMs = 0;
    }
    if (!detectorUpdating && usbConnected && peripheralStarter.started())
    {
        DeviceActivityFault previousActivityFault = deviceActivityMonitor.fault();
        DeviceActivityFault currentActivityFault = deviceActivityMonitor.evaluate(millis());
        handleDeviceActivityTransition(previousActivityFault, currentActivityFault);
        updateDeviceErrorState();
    }
    diagnostics.updateLedStatus(isRunning, deviceError, mqttError, deviceReady);
    ledController.update();

    const uint32_t recoveryTimeoutMs = UsbRecoveryWatchdog::effectiveTimeoutMs(
        appConfig.usbRecoveryTimeoutSeconds, appConfig.readIntervalMs);
    const uint32_t observationReadyAt = usb.observationReadyAtMs();
    const auto recovery = usbRecoveryWatchdog.check(millis(), recoveryTimeoutMs,
                                                    updateInProgress || detectorUpdating, observationReadyAt, usbConnected);
    if (recovery == UsbRecoveryWatchdog::Action::WaitForTelemetry)
    {
        DBG.println("USB recovery watchdog: detector just enumerated, waiting for a telemetry reply.");
    }
    if (recovery == UsbRecoveryWatchdog::Action::RetryPoll)
    {
        DBG.println("USB recovery watchdog: polling was stalled, retrying the detector before restarting.");
        StallRecorder::requestedPoll();
        device_manager.requestStats();
        device_manager.loop();
    }
    if (recovery == UsbRecoveryWatchdog::Action::Restart)
    {
        StallRecorder::beforeWatchdogRestart();
        DBG.print("USB recovery watchdog: no detector response for ");
        DBG.print(recoveryTimeoutMs / 1000);
        DBG.println(" seconds; restarting bridge.");
        usbRecoveryResetMarker = kUsbRecoveryResetMarker;
        DBG.flush();
        delay(100);
        ESP.restart();
    }

    // Keep loop snappy; USB host runs in its own tasks
    StallRecorder::enter(StallStage::Idle);
    delay(5);
}

// =========================
// Startup state machine
// =========================
/**
 * Startup state machine, called from loop() on the Arduino loop task while the
 * bridge is not running. Waits until PeripheralStarter has started USB, then
 * until `startupDelayMs` has elapsed (wraparound-safe) or a serial command
 * triggers an early start. Handles the serial console commands `delay <ms>`,
 * `raw on|off|toggle` and `usb debug on|off|toggle`; none of them is persisted.
 * Starts DeviceManager polling once running.
 *
 * Blocking: `Stream::readStringUntil()` waits up to the Stream timeout
 * (Arduino default 1000 ms) for the line terminator once a byte is available.
 */
static void handleStartupLogic()
{
    if (!peripheralStarter.started())
    {
        ledController.setMode(LedMode::WaitingForStart);
        return;
    }

    if (!isRunning)
    {
        ledController.setMode(LedMode::WaitingForStart);
    }

    // 1) Timer elapsed?
    if (millis() - startupStartTime >= startupDelayMs)
    {
        isRunning = true;
    }

    // 2) User commands on DBG (e.g., CP210x UART)
    if (DBG.available() > 0)
    {
        String command = DBG.readStringUntil('\n');
        command.trim();

        if (command.startsWith("delay "))
        {
            long newDelay = command.substring(6).toInt();
            if (newDelay > 0)
            {
                startupDelayMs = (unsigned long)newDelay;
                startupStartTime = millis(); // reset timer
                DBG.print("Startup delay updated to: ");
                DBG.print(startupDelayMs);
                DBG.println(" ms");
            }
        }
        else if (command.equalsIgnoreCase("raw on"))
        {
            device_manager.setRawLogging(true);
            DBG.println("USB raw logging enabled.");
        }
        else if (command.equalsIgnoreCase("raw off"))
        {
            device_manager.setRawLogging(false);
            DBG.println("USB raw logging disabled.");
        }
        else if (command.equalsIgnoreCase("raw toggle"))
        {
            device_manager.toggleRawLogging();
            DBG.print("USB raw logging toggled ");
            DBG.println(device_manager.rawLoggingEnabled() ? "ON." : "OFF.");
        }
        else if (command.equalsIgnoreCase("usb debug on"))
        {
            diagnostics.setUsbDebugEnabled(true);
        }
        else if (command.equalsIgnoreCase("usb debug off"))
        {
            diagnostics.setUsbDebugEnabled(false);
        }
        else if (command.equalsIgnoreCase("usb debug toggle"))
        {
            diagnostics.toggleUsbDebug();
        }
        else if (ALLOW_EARLY_START && command.length() > 0)
        {
            isRunning = true;
            DBG.println("Early start triggered by user!");
        }
    }

    // 3) If starting now, announce and switch LED to a short "go" blink
    if (isRunning)
    {
        DBG.println("Starting RadPro WiFi Bridge…");
        device_manager.start();
        portalService.enableStatusLogging();
        ledController.triggerPulse(LedPulse::MqttSuccess, 200);
        return;
    }

    // Periodic countdown message once per second
    static unsigned long lastCountdownTime = 0;
    if (millis() - lastCountdownTime >= 1000)
    {
        lastCountdownTime = millis();
        unsigned long remaining = (startupDelayMs - (millis() - startupStartTime)) / 1000;
        DBG.print("Starting in ");
        DBG.print(remaining);
        DBG.println(" seconds…");
    }
}

// =========================
// Main application tasks
// =========================
/**
 * Requests detector statistics once per configured read interval (clamped to
 * kMinReadIntervalMs) and scales the stale pulse-count timeout to three read
 * intervals when that exceeds the default. Called from serviceDetector() on the
 * Arduino loop task while the bridge is running. Non-blocking.
 */
static void runMainLogic()
{
    // Poll rad-pro statistics according to configured interval
    static unsigned long lastStatsRequest = 0;
    unsigned long now = millis();
    uint32_t interval = appConfig.readIntervalMs;
    if (interval < kMinReadIntervalMs)
    {
        interval = kMinReadIntervalMs;
    }
    uint32_t stalePulseTimeoutMs = DeviceActivityMonitor::kDefaultStalePulseTimeoutMs;
    // Guard the multiplication against uint32_t overflow for huge intervals.
    if (interval <= UINT32_MAX / 3 && interval * 3 > stalePulseTimeoutMs)
    {
        stalePulseTimeoutMs = interval * 3;
    }
    deviceActivityMonitor.setStalePulseTimeoutMs(stalePulseTimeoutMs);
    if (now - lastStatsRequest >= interval)
    {
        lastStatsRequest = now;
        StallRecorder::requestedPoll();
        device_manager.requestStats();
    }
}

/**
 * Services the detector link: USB receive-stall recovery, periodic polling and
 * the DeviceManager command queue. Does nothing while a bridge OTA or a Rad Pro
 * firmware update owns USB, or before USB has been started. Runs on the Arduino
 * loop task, also re-entered from serviceDuringDnsWait() and the cooperative
 * network-wait callback. Non-blocking.
 */
static void serviceDetector()
{
    if (updateInProgress || radProUpdater.ownsUsb() || !peripheralStarter.started())
    {
        return;
    }
    usb.serviceReceiveRecovery(deviceReady);
    if (isRunning)
    {
        usbRecoveryWatchdog.recordPollService(millis());
        StallRecorder::ScopedStage stage(StallStage::Poll);
        runMainLogic();
    }
    StallRecorder::ScopedStage stage(StallStage::UsbCommands);
    device_manager.loop();
}

/**
 * BridgeDnsResolver wait callback: keeps the detector and the MQTT connection
 * serviced while the application task waits for a DNS reply (up to the
 * resolver's 15000 ms caller deadline). Must not start another DNS lookup.
 */
static void serviceDuringDnsWait()
{
    // This callback runs on the application task. Neither operation starts a lookup.
    serviceDetector();
    StallRecorder::ScopedStage stage(StallStage::Mqtt);
    mqttPublisher.serviceConnection();
}

/**
 * CooperativePump callback for blocking network waits (HTTP publishers, MQTT):
 * keeps Wi-Fi, the portal web server, the detector, MQTT and the LED serviced.
 * Runs on the waiting application task and blocks about 10 ms per call.
 */
static void serviceCooperativeTasksDuringNetworkWait()
{
    {
        StallRecorder::ScopedStage stage(StallStage::Wifi);
        portalService.maintain();
    }
    {
        StallRecorder::ScopedStage stage(StallStage::Http);
        portalService.process();
    }
    serviceDuringDnsWait();
    diagnostics.updateLedStatus(isRunning, deviceError, mqttError, deviceReady);
    ledController.update();
    delay(10);
    yield();
}

/**
 * Recomputes `deviceError` from the last command result and the activity
 * monitor fault. Called from the command result handler and loop().
 */
static void updateDeviceErrorState()
{
    deviceError = commandError || deviceActivityMonitor.hasFault();
}

/**
 * Drops queued measurements in the OpenSenseMap, GMCMap, Radmon and
 * OpenRadiation publishers so stale readings are never uploaded. Safecast is
 * cleared separately by the callers that need it.
 */
static void clearPendingMeasurementPublishers()
{
    openSenseMapPublisher.clearPendingData();
    gmcMapPublisher.clearPendingData();
    radmonPublisher.clearPendingData();
    openRadiationPublisher.clearPendingData();
}

/**
 * Logs a change of the detector activity fault. Entering a fault also clears
 * the stored measurements and pending publisher data.
 *
 * @param previousFault Fault reported before the triggering event.
 * @param currentFault  Fault reported after it; equal values do nothing.
 */
static void handleDeviceActivityTransition(DeviceActivityFault previousFault, DeviceActivityFault currentFault)
{
    if (previousFault == currentFault)
    {
        return;
    }

    if (currentFault == DeviceActivityFault::None)
    {
        DBG.println("Device telemetry alarm cleared.");
        return;
    }

    DBG.print("Device telemetry alarm: ");
    DBG.println(deviceActivityFaultName(currentFault));
    deviceInfoStore.clearMeasurements();
    clearPendingMeasurementPublishers();
}

/**
 * @param fault Activity fault to describe.
 * @return Static, human-readable description for log lines; never null.
 */
static const char *deviceActivityFaultName(DeviceActivityFault fault)
{
    switch (fault)
    {
    case DeviceActivityFault::None:
        return "none";
    case DeviceActivityFault::PowerOff:
        return "device power is off";
    case DeviceActivityFault::StalePulseCount:
        return "tube pulse count is not advancing";
    case DeviceActivityFault::TelemetryTimeout:
        return "device telemetry timed out";
    }
    return "unknown";
}

/**
 * @param mode LED mode to name.
 * @return Static enumerator name for log lines; never null.
 */
static const char *ledModeName(LedMode mode)
{
    switch (mode)
    {
    case LedMode::Booting:
        return "Booting";
    case LedMode::WaitingForStart:
        return "WaitingForStart";
    case LedMode::WifiConnecting:
        return "WifiConnecting";
    case LedMode::WifiConnected:
        return "WifiConnected";
    case LedMode::DeviceReady:
        return "DeviceReady";
    case LedMode::Error:
        return "Error";
    }
    return "Unknown";
}
