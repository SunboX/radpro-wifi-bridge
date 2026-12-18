/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <WiFi.h>
#include <WiFiManager.h>
#include <esp_wifi_types.h>
#include <ping/ping_sock.h>
#include <vector>
#include <functional>
#include <initializer_list>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include "DeviceInfo/DeviceInfoStore.h"
#include "DeviceInfo/DeviceInfoPage.h"
#include "DeviceInfo/BridgeInfoPage.h"
#include "AppConfig/AppConfig.h"
#include "Led/LedController.h"
#include "Ota/OtaUpdateService.h"
#include "Logging/DebugLogStream.h"
#include "Publishing/PublisherHealth.h"
#include "ConfigPortal/WiFiReconnectPolicy.h"
#include "Network/WiFiOutageHistory.h"

class SafecastPublisher;
class RadProUpdateService;

/**
 * Owns the Wi-Fi station connection and the WiFiManager-based configuration portal.
 *
 * Responsibilities, split across WiFiPortalService<Area>.cpp files:
 * - WiFiPortalService.cpp: lifecycle (begin/connect/maintain/process), restart scheduling, portal power save.
 * - WiFiPortalServiceConnection.cpp: Wi-Fi events, status logging, reconnect, gateway reachability monitor.
 * - WiFiPortalServiceRoutes.cpp: registration of all custom HTTP routes and the /logs.json endpoint.
 * - WiFiPortalServiceTemplates.cpp: LittleFS assets, HTML templates, the WiFiManager menu snippet.
 * - WiFiPortalServiceSecurity.cpp: CSRF token, POST validation, config-change logging.
 * - WiFiPortalServiceBackup.cpp, ...Safecast.cpp, ...OpenRadiation.cpp, ...UsbRecovery.cpp: settings pages.
 * - WiFiPortalServiceOta.cpp, ...RadProUpdate.cpp: bridge OTA and detector firmware update endpoints.
 *
 * Threading: all public methods and every HTTP handler run on the Arduino loop task (HTTP handlers run
 * inside process()). Exceptions are documented per method: handleWiFiEvent() runs on the Arduino-ESP32
 * event task, the gateway ping callbacks on the esp_ping task, and the OTA/manifest workers on their own
 * FreeRTOS tasks.
 */
class WiFiPortalService
{
public:
    using TemplateReplacements = std::vector<std::pair<String, String>>;

    /**
     * Stores references to the shared bridge state. Performs no Wi-Fi, flash, or network I/O.
     *
     * Every referenced object must outlive the service (main.cpp keeps them all in static storage).
     *
     * @param config Live application settings. Portal POST handlers modify it and persist it through @p store.
     * @param store NVS-backed settings store used to save portal changes.
     * @param info Detector metadata and live readings for /device, /metrics, locale, and OpenRadiation previews.
     * @param logPort Debug log sink; also the source of the /logs.json ring buffer.
     * @param led LED fault indicator; Wi-Fi, portal, and NVS faults are raised and cleared here.
     * @param openSenseMapHealth Publisher health shown on /bridge and /bridge.json.
     * @param gmcMapHealth Publisher health shown on /bridge and /bridge.json.
     * @param radmonHealth Publisher health shown on /bridge and /bridge.json.
     * @param openRadiationHealth Publisher health shown on /bridge; also supplies the last report UUID for
     *                            /openradiation and /openradiation/latest.
     * @param safecastHealth Publisher health shown on /bridge and /bridge.json.
     */
    WiFiPortalService(AppConfig &config,
                      AppConfigStore &store,
                      DeviceInfoStore &info,
                      DebugLogStream &logPort,
                      LedController &led,
                      const PublisherHealth &openSenseMapHealth,
                      const PublisherHealth &gmcMapHealth,
                      const PublisherHealth &radmonHealth,
                      const PublisherHealth &openRadiationHealth,
                      const PublisherHealth &safecastHealth);

    /**
     * Configures WiFiManager (10 s connect timeout with 1 retry, AP 192.168.4.1/24 on channel 1, custom head
     * and menu), disables Arduino auto-reconnect, registers the Wi-Fi event handler, creates the CSRF token,
     * loads the menu snippet from LittleFS, and installs the callback that registers the custom routes.
     *
     * Call once from setup() after the settings are loaded and before connect(). Reads LittleFS but does not
     * block on the network.
     */
    void begin();

    /**
     * Joins the stored Wi-Fi network or runs the WiFiManager configuration portal.
     *
     * - forcePortal == false with stored credentials: WiFiManager::autoConnect(). Blocks for the connect attempt
     *   (10 s timeout, 1 retry) and, if that fails, for the 30 s configuration-portal timeout, which WiFiManager
     *   restarts on portal web activity.
     * - No stored credentials (forced or not): onboarding portal with no timeout. Blocks until the user
     *   submits credentials in the captive portal.
     * - forcePortal == true with stored credentials: starts the portal non-blocking; maintain() keeps retrying
     *   the stored network in the background.
     *
     * Raises FaultCode::WifiPortalStuck on failure and clears the Wi-Fi faults once an IP address is known.
     * Call from setup() on the loop task.
     *
     * @param forcePortal true to open the configuration portal instead of trying autoConnect() first.
     * @return true when connected, or when the background recovery portal is running; false otherwise.
     */
    bool connect(bool forcePortal);

    /**
     * Periodic Wi-Fi housekeeping: starts or stops the web portal as the station connects or disconnects,
     * flags a DHCP timeout (WiFiReconnectPolicy::kDhcpTimeoutMs), schedules a reconnect whenever the station
     * is offline, retries the stored network every WiFiReconnectPolicy::kRetryIntervalMs, runs the gateway
     * monitor, persists the Wi-Fi outage history (WiFiOutageRecorder::service()), and performs a scheduled
     * restart.
     *
     * Call from the loop task every iteration; it is also called from the cooperative pump during network
     * waits. Does not block, except for a due NVS write of the outage history (a few milliseconds) and a due
     * restart, which calls ESP.restart() after a 100 ms delay and never returns.
     */
    void maintain();

    /**
     * Services the WiFiManager web server and captive-portal DNS while a portal is active. HTTP handlers run
     * synchronously inside this call; most return quickly, but some block for network I/O (see
     * handleOpenRadiationLatest(), handleSafecastPost()) or restart the device (GET /restart).
     *
     * Call from the loop task every iteration; it is also called from the cooperative pump during network waits.
     */
    void process();

    /**
     * Consumes a pending AppConfigStore save request and only logs that it is ignored. Settings are saved by
     * the dedicated portal routes; the WiFiManager parameter save path is deprecated.
     */
    void syncIfRequested();

    /** Logs the Wi-Fi status (only once status logging is enabled) and the portal state. Currently unused. */
    void dumpStatus();

    /**
     * Enables Wi-Fi status logging once the bridge starts running and logs the current status immediately.
     * Later calls are no-ops; logging cannot be disabled again.
     */
    void enableStatusLogging();

    /**
     * Sets the hook that prepares the bridge for a firmware update (stops USB polling and publishers).
     *
     * notifyOtaStart() invokes it at most once per boot, on the loop task, before the first OTA session starts.
     *
     * @param cb Callback stored by value; may be empty to disable the hook.
     */
    void setOtaStartCallback(std::function<void()> cb);

    /**
     * Enables the Safecast test upload and /diagnostics/safecast.json.
     *
     * @param publisher Publisher used by the portal; must outlive the service. Without it these routes report
     *                  that Safecast is unavailable.
     */
    void setSafecastPublisher(SafecastPublisher &publisher);

    /**
     * Enables the detector firmware update routes and the guards that reject bridge OTA, settings changes,
     * and restarts while a detector update owns USB.
     *
     * @param updater Detector update service; must outlive the service.
     */
    void setRadProUpdater(RadProUpdateService &updater) { radProUpdater_ = &updater; }

private:
    /**
     * Clears pending reconnect state before the onboarding portal starts and logs the AP name.
     * WiFiManager starts the AP itself.
     *
     * @param ssid Name of the configuration AP; only logged.
     */
    void prepareConfigPortalAp(const String &ssid);
    friend class MqttPublisher;
    friend class OpenSenseMapPublisher;
    friend class RadmonPublisher;
    friend class GmcMapPublisher;
    friend class SafecastPublisher;

    /** Applies config_.deviceName as the WiFiManager hostname and makes sure the custom routes are attached. */
    void refreshParameters();

    /**
     * Loads and applies the custom menu snippet and installs the WiFiManager web server callback that
     * registers all custom routes whenever WiFiManager creates its WebServer. Runs only once; later calls
     * just log and return.
     */
    void attachParameters();

    /**
     * Handles Arduino-ESP32 Wi-Fi events: logs connections, tracks the IP wait and reconnect state, resets
     * the gateway monitor, toggles portal power save, and sets or clears the Wi-Fi LED faults.
     *
     * Runs on the Arduino-ESP32 event task (registered through WiFi.onEvent()), not on the loop task.
     *
     * @param event Event identifier.
     * @param info Event payload; only the union member that belongs to @p event is valid.
     */
    void handleWiFiEvent(WiFiEvent_t event, WiFiEventInfo_t info);

    /** Logs Wi-Fi status transitions and the IP details once per connection, if status logging is enabled. */
    void logStatusIfNeeded();

    /**
     * Logs SSID, IP address, gateway, netmask, and RSSI once per address. Ignores 0.0.0.0. While status logging
     * is disabled it only records @p ip so the details are logged after logging is enabled.
     *
     * @param ip Station IP address.
     * @param gateway Default gateway address.
     * @param mask Subnet mask.
     */
    void logConnectionDetails(const IPAddress &ip, const IPAddress &gateway, const IPAddress &mask);

    /** Logs the connection details or "Wi-Fi not connected." if status logging is enabled. */
    void logStatus();

    /**
     * Starts one reconnect attempt: records the attempt time (0 is stored as 1 because 0 means "none"), selects
     * AP+STA while the configuration portal is active and STA otherwise, then disconnects and connects through
     * the Wi-Fi driver. If that fails it calls WiFi.begin() with the last known SSID and passphrase, or with the stored credentials.
     *
     * Non-blocking; the result arrives through handleWiFiEvent(). Logs the SSID but never the passphrase.
     */
    void attemptReconnect();

    /**
     * Applies a finished gateway probe to the health state and starts the next probe every
     * WiFiReconnectPolicy::kGatewayProbeIntervalMs. After WiFiReconnectPolicy::kGatewayFailureThreshold
     * consecutive failures on a previously reachable gateway it forces a reconnect (stale-link recovery).
     *
     * @param connected Result of stationOnline(). Probes run only while connected, with no reconnect
     *                  pending, no probe in flight, and a known gateway.
     */
    void maintainGatewayMonitor(bool connected);

    /**
     * Asks the Wi-Fi driver whether the station is associated and has an IPv4 address.
     *
     * The reconnect state machine uses this instead of `WiFi.status()`, which Arduino-ESP32 3.3.12 leaves at
     * WL_CONNECTED after a disconnect with WIFI_REASON_AUTH_EXPIRE (see
     * WiFiReconnectPolicy::isStationOnline()).
     *
     * Does not block beyond the driver's API lock. Safe on the loop task and the Wi-Fi event task.
     *
     * @return true when esp_wifi_sta_get_ap_info() reports an access point and the station address is not
     *         0.0.0.0.
     */
    bool stationOnline() const;

    /**
     * Starts one asynchronous ICMP echo (1 request, 1000 ms timeout) to @p gateway through esp_ping.
     *
     * The session is deleted in onGatewayPingEnd(), or here if it cannot be started.
     *
     * @param gateway IPv4 address to ping.
     * @param now Current millis() value in ms; stored as the probe start time (0 is stored as 1).
     * @return true if the probe is running; false if the session could not be created or started (logged).
     */
    bool startGatewayProbe(const IPAddress &gateway, unsigned long now);

    /**
     * Forgets the current gateway lease: bumps the lease generation so results of in-flight probes are
     * discarded, stores the gateway to monitor, and clears the health state.
     *
     * Called from handleWiFiEvent() on the event task and from maintainGatewayMonitor() on the loop task.
     *
     * @param gateway Gateway to monitor; the default 0.0.0.0 disables probing until the next GOT_IP event.
     */
    void resetGatewayMonitor(const IPAddress &gateway = IPAddress());

    /**
     * Logs a one-line outage summary (WiFiOutage::formatSummary()): duration, disconnects by class, reconnect
     * attempts, and the first and last failure reasons. Contains no SSID or credentials.
     *
     * Called from handleWiFiEvent() on the Wi-Fi event task. The line is written with a single println() so
     * output of the loop task cannot split it.
     *
     * @param prefix Text that starts the line, for example "Wi-Fi outage ended". Must not be null.
     * @param outage Closed outage to describe.
     */
    void logOutage(const char *prefix, const WiFiOutage::Record &outage);

    /**
     * esp_ping success callback; records the success under gatewayProbeLock_. Runs on the esp_ping task.
     *
     * @param handle Ping session (unused).
     * @param args The WiFiPortalService instance passed as cb_args; never null.
     */
    static void onGatewayPingSuccess(esp_ping_handle_t handle, void *args);

    /**
     * esp_ping timeout callback. Intentionally empty: a probe without a success callback counts as failed.
     *
     * @param handle Ping session (unused).
     * @param args The WiFiPortalService instance (unused).
     */
    static void onGatewayPingTimeout(esp_ping_handle_t handle, void *args);

    /**
     * esp_ping end callback; deletes the session and publishes the result and its lease generation under
     * gatewayProbeLock_ for maintainGatewayMonitor(). Runs on the esp_ping task.
     *
     * @param handle Ping session to delete.
     * @param args The WiFiPortalService instance passed as cb_args; never null.
     */
    static void onGatewayPingEnd(esp_ping_handle_t handle, void *args);

    /**
     * Sends the OpenRadiation settings page (built inline, not from a template) with HTTP 200.
     *
     * The page embeds the stored API key and user password as escaped input values. No-op when the web server
     * is not running.
     *
     * @param message Optional notice shown above the form. Inserted without escaping, so it must be trusted
     *                text; callers pass fixed strings.
     */
    void sendOpenRadiationForm(const String &message = String());

    /**
     * Handles POST /openradiation after requirePortalPost(): trims and validates the fields (latitude and
     * longitude clamped, accuracy >= 0, measurement height parsed strictly and clamped, unknown measurement
     * environments ignored), updates config_ in place, and saves it to NVS when something changed.
     *
     * config_ keeps the new values even if the NVS write fails; the LED shows FaultCode::NvsWriteFailure then.
     * Responds with the settings page and a status notice.
     */
    void handleOpenRadiationPost();

    /**
     * Handles GET /openradiation/dry-run: responds 200 with the JSON payload that would be published, built
     * from the current settings and live detector data (placeholders where data is missing) with secrets
     * redacted, or 503 with a JSON error. Sends nothing to OpenRadiation.
     */
    void handleOpenRadiationDryRun();

    /**
     * Handles GET /openradiation/latest: looks up the last published measurement on request.openradiation.net
     * and responds with an HTML summary (200) or an error page (404, 502, or 503).
     *
     * Blocks the loop task without servicing MQTT: DNS lookup, up to 15 s TCP connect, up to 120 s TLS handshake
     * (WiFiClientSecure default, not lowered here), 15 s for the status line, and 1.5 s for the body (at most
     * 2048 bytes are kept).
     */
    void handleOpenRadiationLatest();

    /**
     * Renders /portal/safecast.html for @p viewConfig. The stored API key is never sent back; only a masked
     * placeholder is shown. No-op when the web server is not running.
     *
     * @param viewConfig Settings to show; may be an unsaved candidate so rejected input stays in the form.
     * @param message Optional notice; HTML-escaped. Empty hides the notice.
     * @param resultHtml Optional pre-escaped HTML block with the test-upload result; inserted verbatim.
     */
    void sendSafecastForm(const AppConfig &viewConfig,
                          const String &message = String(),
                          const String &resultHtml = String());

    /**
     * Handles POST /safecast after requirePortalPost(). Builds a candidate from the form (an empty API key keeps
     * the stored key) and validates it with SafecastConfig::resolve().
     *
     * - safecastAction == "test": sends a test upload with the unsaved candidate. Blocks the loop task for the
     *   duration of SafecastPublisher::sendTestUpload().
     * - otherwise: saves the candidate to NVS and updates config_ only if the write succeeds.
     *
     * Responds with the Safecast page and a status notice.
     */
    void handleSafecastPost();

    /**
     * Renders /portal/backup.html with an optional notice.
     *
     * @param message Notice text; a leading "ERROR:" marks it as an error and is stripped. Empty hides the notice.
     */
    void sendConfigBackupPage(const String &message = String());

    /**
     * Renders /portal/usb-recovery.html with the stored USB recovery timeout (the default value is shown in
     * minutes while recovery is disabled).
     *
     * @param noticeKey Optional locale key of the notice to show (for example "T_USB_RECOVERY_SAVED");
     *                  nullptr hides the notice.
     * @param error true to style the notice as an error.
     */
    void sendUsbRecoveryForm(const char *noticeKey = nullptr, bool error = false);

    /**
     * Handles POST /usb-recovery after requirePortalPost(). With the "enabled" field present, parses
     * "timeoutMinutes" via UsbRecoverySettings::parseMinutes(); without it, stores 0 (recovery disabled).
     * Saves to NVS and updates config_ only if the write succeeds. Responds with the USB recovery page.
     *
     * Must only be called from a route handler (dereferences manager_.server without a null check).
     */
    void handleUsbRecoveryPost();

    /**
     * Handles GET /backup.json: sends exportConfigJson() as a no-cache attachment named
     * radpro-wifi-bridge-config.json. The file contains all credentials in plain text.
     */
    void handleConfigDownload();

    /**
     * Handles POST /backup/restore after requirePortalPost(): imports the JSON from the "configJson" field
     * (or the raw "plain" body). On success it responds with the backup page, stops both portals, and schedules
     * a restart in 1.5 s; on failure it responds with the error.
     */
    void handleConfigRestore();

    /**
     * Serializes all persisted settings for backup, including passwords and API keys in plain text, plus the
     * schema id, the bridge firmware version, and the current millis() value as "generatedMs".
     *
     * @return Pretty-printed JSON document.
     */
    String exportConfigJson() const;

    /**
     * Applies a backup JSON document to a copy of config_ and saves it to NVS.
     *
     * Missing keys keep their current values. Strings are trimmed, the MQTT port must be 1-65535 (other values
     * are ignored), coordinates are clamped, and the read interval is raised to kMinReadIntervalMs. On success
     * config_ is replaced, the hostname refreshed, and a Wi-Fi reconnect marked pending.
     *
     * @param body JSON text from the restore form.
     * @param errorMessage Set to a user-facing reason on failure; cleared on entry.
     * @return true if the settings were saved; false for invalid JSON, an invalid USB recovery timeout, or an
     *         NVS write failure (which also raises FaultCode::NvsWriteFailure).
     */
    bool importConfigJson(const String &body, String &errorMessage);

    /**
     * Escapes &, <, >, " and ' for HTML text and attribute values. Also used by the publisher portal forms.
     *
     * @param value Raw text.
     * @return Escaped copy.
     */
    static String htmlEscape(const String &value);

    /**
     * Renders /portal/ota.html with an optional notice.
     *
     * @param message Notice text; a leading "ERROR:" marks it as an error and is stripped. Empty hides the notice.
     */
    void sendOtaPage(const String &message = String());

    /**
     * Registers the /radpro-update page, script, status, and POST action routes. Called from the WiFiManager
     * web server callback; requires manager_.server to be non-null.
     */
    void registerRadProUpdateRoutes();

    /**
     * Loads an HTML template from LittleFS, applies @p replacements, and responds 200 text/html.
     *
     * If the template cannot be read, /portal/menu.html falls back to a fresh menu cache load; any other path
     * gets a 500 response from sendTemplateError().
     *
     * @param path Absolute LittleFS path, for example "/portal/mqtt.html".
     * @param replacements Placeholder/value pairs applied in order (see applyTemplateReplacements()).
     * @return true if the page was sent; false if the web server is not running (nothing sent) or the template
     *         is missing (a 500 response was already sent).
     */
    bool sendTemplate(const char *path, const TemplateReplacements &replacements);

    /**
     * Reads a whole LittleFS file into memory, attempting one remount if the file cannot be opened.
     *
     * @param path Absolute LittleFS path.
     * @param out Receives the file content; cleared and filled only on success. Holds the whole file on the heap.
     * @return true if the file was read; false if it is missing or LittleFS is unavailable (logged).
     */
    bool readFile(const char *path, String &out);

    /**
     * Responds 500 text/plain "Template not found: <path>". Only logs if the web server is not running.
     *
     * @param path Template or asset path to name in the response.
     */
    void sendTemplateError(const char *path);

    /**
     * Loads /portal/menu.html into the menu cache if the cache is empty and, once the routes are attached,
     * re-applies it to WiFiManager for the current locale.
     */
    void ensureMenuHtmlLoaded();

    /**
     * Renders the cached menu snippet for @p locale and hands it to WiFiManager::setCustomMenuHTML().
     *
     * WiFiManager keeps the pointer, not a copy, so menuHtmlRendered_ must stay unchanged until this method
     * runs again. No-op while the menu cache is empty. Also substitutes {{CSRF_TOKEN}} (creating the token
     * if needed) for the restart form; the token is fixed until reboot, so the cached render stays valid.
     *
     * @param locale Locale code substituted for {{PORTAL_LOCALE}}, "en" or "de".
     */
    void applyMenuHtmlForLocale(const String &locale);

    /**
     * Tries to mount LittleFS again (without formatting) after an asset could not be opened. Always attempts
     * LittleFS.begin(); logs the outcome and the file tree on success.
     *
     * @param context Path or operation that failed; only logged.
     * @return true if LittleFS is mounted afterwards.
     */
    bool remountLittleFsIfNeeded(const char *context);

    /**
     * Logs the LittleFS file tree for diagnostics.
     *
     * @param reason Flash string that explains why the tree is dumped; only logged.
     */
    void dumpFilesystemContents(const __FlashStringHelper *reason);

    /**
     * Streams a LittleFS file as the HTTP 200 response, attempting one remount if the file cannot be opened.
     *
     * @param path Absolute LittleFS path.
     * @param contentType MIME type for the Content-Type header.
     * @return true if bytes were streamed; false if the web server is not running, the file is missing (nothing
     *         sent), or streaming sent 0 bytes. The caller sends the error response.
     */
    bool sendStaticFile(const char *path, const char *contentType);

    /**
     * Replaces every occurrence of each placeholder, in list order, so a value inserted by an earlier pair
     * can be replaced by a later pair.
     *
     * @param content Template text, modified in place.
     * @param replacements Placeholder/value pairs.
     */
    void applyTemplateReplacements(String &content, const TemplateReplacements &replacements);

    /**
     * Appends {{LOCALE}} and {{CSRF_TOKEN}} to @p replacements and creates the CSRF token if needed.
     *
     * @param replacements List to extend.
     */
    void appendCommonTemplateVars(TemplateReplacements &replacements);

    /**
     * Validates a state-changing POST: all required fields plus the CSRF field must be present, the CSRF token
     * must match, and a running detector update must not be disturbed (only /radpro-update/ routes pass while
     * it owns USB, and /ota/ routes are blocked while it blocks bridge updates).
     *
     * On rejection it responds 400 (missing fields), 403 (bad token), or 409 (detector update) through
     * rejectPortalPost().
     *
     * @param route Route path used for logging and the update-lock checks; nullptr is logged as "<unknown>".
     * @param requiredFields Field names that must be present in addition to the CSRF field.
     * @param jsonResponse true to send JSON errors (for fetch() endpoints), false for text/plain.
     * @return true if the handler may continue; false if a rejection was sent or the web server is not running.
     */
    bool requirePortalPost(const char *route,
                           std::initializer_list<const char *> requiredFields = {},
                           bool jsonResponse = false);

    /**
     * Logs and sends a POST rejection.
     *
     * @param route Route path for the log; nullptr is logged as "<unknown>".
     * @param code HTTP status code.
     * @param message User-facing reason.
     * @param jsonResponse true to send {"error": message} with no-cache headers, false for text/plain.
     */
    void rejectPortalPost(const char *route, int code, const String &message, bool jsonResponse);

    /**
     * @return Remote IP address of the request being handled, or an empty string when the web server is not running.
     */
    String currentClientIp() const;

    /**
     * Generates a 128-bit token from esp_random(). esp_random() delivers hardware random numbers only while
     * the Wi-Fi or Bluetooth radio is enabled.
     *
     * @return 32 lowercase hex characters.
     */
    String generateCsrfToken() const;

    /** Creates the CSRF token on first use. The token stays valid until the next reboot. */
    void ensureCsrfToken();

    /**
     * @return Hidden "csrf" form input with the escaped token. Call ensureCsrfToken() first; otherwise the
     *         value is empty and the POST will be rejected.
     */
    String csrfHiddenInput() const;

    /**
     * Logs a successful settings save with the route, client IP, and changed field names (never values).
     *
     * @param route Route that saved the settings.
     * @param changedFields Names of the changed AppConfig fields.
     */
    void logConfigSave(const char *route, const std::vector<String> &changedFields);

    /**
     * Compares the persisted AppConfig fields of two configurations.
     *
     * @param before Settings before the change.
     * @param after Settings after the change.
     * @return Names of the fields that differ, in a fixed order. Fields missing from the list in the
     *         implementation are never reported.
     */
    std::vector<String> collectChangedConfigFields(const AppConfig &before, const AppConfig &after) const;

    /**
     * Handles GET /logs.json?after=<id>: returns the buffered log lines newer than the cursor as JSON
     * (lines, count, returnedCount, oldest, latest, reset). Stops adding lines once the JsonDocument runs out
     * of memory.
     */
    void handleLogsJson();

    /**
     * Disables Wi-Fi modem sleep and sets the maximum TX power (78 = 19.5 dBm in 0.25 dBm steps) while the
     * SoftAP runs, so captive-portal clients stay connected. Remembers the previous power-save mode.
     * Idempotent. Called from handleWiFiEvent() on the event task.
     */
    void disablePortalPowerSave();

    /**
     * Restores the power-save mode saved by disablePortalPowerSave(). The TX power is not restored.
     * Called from handleWiFiEvent() on the event task.
     */
    void restorePortalPowerSave();

    /**
     * Logs one line with the Wi-Fi status, portal flags, Wi-Fi mode, station and AP addresses, AP client count,
     * and SSIDs.
     *
     * @param context Short label for the call site; nullptr or "" omits it.
     */
    void logPortalState(const char *context);

    /**
     * @return true if the Wi-Fi driver has a station SSID configured, or the Arduino WiFi layer reports a
     *         stored SSID or passphrase.
     */
    bool hasStoredCredentials() const;

    /**
     * Schedules ESP.restart() 1500 ms from now; maintain() performs it. A later call moves the deadline.
     *
     * @param reason Short reason for the log; may be nullptr.
     */
    void scheduleRestart(const char *reason);

    /**
     * @return "de" if the detector locale starts with "de" (case-insensitive), otherwise "en".
     */
    String resolvePortalLocale() const;

    /**
     * Handles GET /ota/status: responds with the current and latest known firmware versions and the OTA
     * progress as JSON. Starts a background manifest refresh if the cached result is older than 5 minutes.
     */
    void handleOtaStatus();

    /**
     * Handles POST /ota/fetch: fires the OTA start hook and starts the "otaRemote" task (8 KiB stack, priority 1,
     * core 1), which downloads and flashes the published release. Responds 200 {"started":true}, 409 if an OTA
     * is already running, 503 without Wi-Fi, or 500 if the task cannot be created.
     */
    void handleOtaFetch();

    /**
     * Handles POST /ota/upload/begin: starts a browser-driven OTA session from the manifest JSON in the raw
     * request body and fires the OTA start hook. Responds 200, 400 (missing or rejected manifest), or 409.
     */
    void handleOtaUploadBegin();

    /**
     * Handles POST /ota/upload/part/begin with the fields "path", "offset" (flash offset, decimal), and
     * "size" (bytes, decimal). OtaUpdateService validates the region. Responds 200, 400, or 409.
     */
    void handleOtaUploadPartBegin();

    /**
     * Handles POST /ota/upload/part/chunk: base64-decodes the raw body into the reusable chunk buffer and
     * writes it to the open part. Responds 200 with the byte count, 400 (decode error), 409, or 500.
     */
    void handleOtaUploadPartChunk();

    /**
     * Handles POST /ota/upload/part/finish: finalizes the open part. Responds 200, 409, or 500.
     */
    void handleOtaUploadPartFinish();

    /**
     * Handles POST /ota/upload/finish: completes the OTA session, remounts LittleFS, and schedules a restart in
     * 1.5 s. Responds 200 {"ok":true,"reboot":true} or 500.
     */
    void handleOtaUploadFinish();

    /**
     * Handles POST /ota/cancel: aborts the OTA session, remounts LittleFS, and clears the progress. Always 200.
     */
    void handleOtaCancel();

    /** One flashable entry of an ESP Web Tools manifest. */
    struct ManifestPart
    {
        String path;         ///< File path relative to the manifest base URL.
        uint32_t offset = 0; ///< Flash offset in bytes.
    };

    /**
     * Extracts the parts of the first build in an ESP Web Tools manifest.
     *
     * @param manifestJson Manifest text.
     * @param parts Receives the parts; cleared when an entry has no path.
     * @param version Receives the manifest "version" (empty if absent).
     * @param error Receives the reason on failure.
     * @return false if the JSON is invalid, has no builds or parts, or an entry has no path.
     */
    bool parseManifestParts(const String &manifestJson, std::vector<ManifestPart> &parts, String &version, String &error);

    /**
     * Downloads the published manifest over HTTPS (HTTPClient timeout 15 s, redirects followed; the TLS
     * handshake keeps the WiFiClientSecure default of 120 s).
     *
     * Blocking; called only from the OTA and manifest worker tasks.
     *
     * @param manifestJson Receives the manifest text; the whole response is kept in memory.
     * @param version Receives the manifest "version", or "unknown" if absent.
     * @param error Receives the reason on failure.
     * @return false if Wi-Fi is down, the request fails, the status is not 200, or the JSON is invalid.
     */
    bool fetchRemoteManifest(String &manifestJson, String &version, String &error);

    /**
     * Downloads one part over HTTPS (20 s HTTP timeout) and streams it into flash through OtaUpdateService
     * in chunks of up to 1 KiB, updating the progress counters.
     *
     * Blocking; called only from the "otaRemote" task.
     *
     * @param baseUrl URL prefix; a missing trailing slash is added.
     * @param path Part path appended to @p baseUrl and passed to OtaUpdateService.
     * @param offset Flash offset in bytes.
     * @param error Receives the reason on failure.
     * @return false on a Wi-Fi, HTTP status, missing Content-Length, stream read, or flash write error.
     */
    bool downloadRemotePart(const String &baseUrl, const String &path, uint32_t offset, String &error);

    /** Clears the OTA progress message and byte counters under otaLock_. Safe from any task. */
    void resetOtaProgress();

    /**
     * Replaces the OTA progress message and byte counters under otaLock_. Safe from any task.
     *
     * @param message Progress text shown by /ota/status.
     * @param totalBytes Expected size of the current part in bytes; 0 if unknown.
     * @param writtenBytes Bytes written so far.
     */
    void setOtaProgress(const String &message, size_t totalBytes, size_t writtenBytes);

    /**
     * Updates the written-byte counter under otaLock_. Safe from any task.
     *
     * @param writtenBytes Bytes of the current part written so far.
     */
    void updateOtaBytes(size_t writtenBytes);

    /**
     * Replaces the OTA progress message under otaLock_. Safe from any task.
     *
     * @param message Progress text shown by /ota/status.
     */
    void setOtaMessage(const String &message);

    /**
     * Decodes base64 text with mbedTLS.
     *
     * @param input Base64 text; must not be empty.
     * @param out Receives the decoded bytes; resized to the decoded length on success, unspecified on failure.
     * @param error Receives the reason on failure.
     * @return false for empty input or invalid base64.
     */
    bool decodeBase64Chunk(const String &input, std::vector<uint8_t> &out, String &error);

    /** Invokes the OTA start hook the first time an OTA session starts after boot; later calls do nothing. */
    void notifyOtaStart();

    /**
     * Starts the "otaManifest" task (8 KiB stack, priority 1, core 1) to refresh the latest published version,
     * unless one is already running or the last check is younger than 5 minutes and @p force is false.
     *
     * @param force true to ignore the 5-minute cache.
     */
    void refreshLatestRemoteVersion(bool force);

    /**
     * FreeRTOS entry point of the "otaRemote" task: runs runRemoteFetchTask(), clears otaTaskHandle_, and
     * deletes the task.
     *
     * @param param The WiFiPortalService instance; never null.
     */
    static void otaTaskThunk(void *param);

    /**
     * Downloads the published manifest, flashes all writable parts (bootloader and partition table are
     * skipped), finishes the OTA session, and schedules a restart. On failure aborts the session, remounts
     * LittleFS, and leaves the reason in the progress message. Runs on the "otaRemote" task.
     */
    void runRemoteFetchTask();

    /**
     * FreeRTOS entry point of the "otaManifest" task: runs runManifestFetchTask(), clears the task handle and
     * the force flag, and deletes the task.
     *
     * @param param The WiFiPortalService instance; never null.
     */
    static void manifestTaskThunk(void *param);

    /**
     * Fetches the published manifest and stores the latest version or the error together with the check time.
     * Runs on the "otaManifest" task.
     *
     * @param force Forwarded refresh flag; currently unused.
     */
    void runManifestFetchTask(bool force);

    /**
     * Sends a JSON response with no-cache headers. No-op when the web server is not running.
     *
     * @param code HTTP status code.
     * @param body Serialized JSON.
     */
    void sendJson(int code, const String &body);

    AppConfig &config_;
    AppConfigStore &store_;
    DeviceInfoStore &deviceInfo_;
    DeviceInfoPage deviceInfoPage_;
    BridgeInfoPage bridgeInfoPage_;
    WiFiManager manager_;
    DebugLogStream &log_;
    LedController &led_;
    const PublisherHealth &openRadiationHealth_;
    SafecastPublisher *safecastPublisher_ = nullptr;
    RadProUpdateService *radProUpdater_ = nullptr;

    bool paramsAttached_;
    String csrfToken_;
    String menuHtml_;
    String menuHtmlRendered_;
    String menuHtmlLocale_;
    wl_status_t lastStatus_;
    WiFiEventId_t wifiEventId_;
    IPAddress lastIp_;
    bool hasLoggedIp_;
    bool loggingEnabled_ = false;
    bool pendingReconnect_ = false;
    unsigned long lastReconnectAttemptMs_ = 0;
    unsigned long waitingForIpSinceMs_ = 0;
    IPAddress monitoredGateway_;
    WiFiReconnectPolicy::GatewayHealthState gatewayHealth_;
    unsigned long lastGatewayProbeMs_ = 0;
    uint32_t gatewayLeaseGeneration_ = 0;
    uint32_t gatewayProbeGeneration_ = 0;
    uint32_t gatewayProbeResultGeneration_ = 0;
    bool gatewayProbeInFlight_ = false;
    bool gatewayProbeFinished_ = false;
    bool gatewayProbeSucceeded_ = false;
    portMUX_TYPE gatewayProbeLock_ = portMUX_INITIALIZER_UNLOCKED;
    bool onboardingMode_ = false;
    String lastKnownSsid_;
    String lastKnownPass_;
    bool portalPsDisabled_ = false;
    wifi_ps_type_t previousPsType_ = WIFI_PS_MIN_MODEM;
    bool routesRegistered_ = false;
    bool restartScheduled_ = false;
    unsigned long restartAtMs_ = 0;
    OtaUpdateService otaService_;
    bool otaUploadOk_ = true;
    String otaProgressMessage_;
    size_t otaBytesExpected_ = 0;
    size_t otaBytesWritten_ = 0;
    unsigned long otaLastProgressMs_ = 0;
    String latestRemoteVersion_;
    String latestRemoteError_;
    unsigned long latestRemoteCheckMs_ = 0;
    std::vector<uint8_t> otaChunkBuffer_;
    TaskHandle_t otaTaskHandle_ = nullptr;
    portMUX_TYPE otaLock_ = portMUX_INITIALIZER_UNLOCKED;
    TaskHandle_t manifestTaskHandle_ = nullptr;
    bool manifestForceRefresh_ = false;
    std::function<void()> onOtaStart_;
    bool otaHooksFired_ = false;
};
