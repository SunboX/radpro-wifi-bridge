# MQTT & Home Assistant Integration

This guide walks through configuring the RadPro WiFi Bridge to publish RadPro telemetry over MQTT and explains how Home Assistant automatically discovers the exposed entities.

![RadPro WiFi Bridge sensors rendered inside Home Assistant](pictures/radpro_wifi_bridge_mqtt_home_assistant.png)

## 1. Prepare Your MQTT Broker

1. Run an MQTT broker such as Mosquitto (Home Assistant add-on or stand-alone).
2. Create a dedicated MQTT user/password, or enable anonymous access:
   - **Home Assistant add-on:** set `anonymous: true` under the add-on options, *or* add a user in Home Assistant and grant MQTT access.
3. Note the broker host/IP and port (default 1883).

> **Tip:** A `MQTT connect failed: 5` log on the bridge means the broker rejected the credentials. `MQTT connect failed: -1` or `-2` usually means the bridge cannot open the TCP connection to the broker.

## 2. Configure MQTT in the Portal

1. Power the bridge and connect via Wi-Fi/Captive portal.
2. Open **Configure MQTT**:
   - Toggle **Enable MQTT publishing**.
   - Fill in the broker host, port and credentials. The optional `mqttClient` setting is the first part of the client ID.
   - Adjust the base topic (`mqttTopic`) and full topic template (`mqttFullTopic`) if you want to customise the namespace. Defaults yield `stat/radpro/<deviceid>/<leaf>`.
   - Set the RadPro polling interval (`readIntervalMs`, minimum 500 ms).
3. Save to write the settings to NVS; the bridge will reconnect with the new details.

![MQTT configuration page](pictures/radpro_wifi_bridge_screens/MQTT_Settings.png)

## 3. Published Topics

Once connected, every RadPro response is forwarded to MQTT. The bridge publishes (retained) leaves such as:

- `bridgeVersion`, `deviceId`, `deviceFirmware`, `devicePower`
- `deviceBatteryVoltage`, `deviceBatteryPercent`
- `tubePulseCount`, `tubeRate`, `tubeDoseRate`, `tubeDeadTime`, `tubeDeadTimeCompensation`
- `tubeHvFrequency`, `tubeHvDutyCycle`
- Diagnostic entries like `randomData` or `dataLog` (not retained)

`bridgeVersion` is the firmware version of the bridge itself. `deviceFirmware` is
the firmware the detector reports in its `GET deviceId` reply, for example
`Rad Pro 3.2`. The detector reports it once after it is attached, so the topic
updates after a detector firmware update when the detector reconnects.
- A retained bridge `availability` status (`online` or `offline`). Its topic uses
  the bridge's `esp32s3-<MAC>` identifier instead of the detector ID, following
  the same topic templates. With default settings it is
  `stat/radpro/esp32s3-<MAC>/availability`.

- A retained `detector` topic next to `availability` (with default settings
  `stat/radpro/esp32s3-<MAC>/detector`). It holds the slug of the detector ID
  currently attached, or `(none)` while no detector is attached or before the
  attached detector has answered `GET deviceId`.

Every discovered entity requires both topics (`availability_mode: all`): the
bridge must be `online`, and the `detector` topic must name the entity's own
detector. Home Assistant creates one device per detector ID. When you unplug a
detector or connect a different one, the entities of the previous detector
become unavailable instead of showing their last retained readings as if they
were current. Entities discovered by firmware 1.15.27 and older only use the
bridge `availability` topic. They are updated when the bridge announces that
detector again.

The MQTT client ID defaults
to `radpro-bridge-esp32s3-<MAC>` and stays the same when a detector connects or
Wi-Fi reconnects. This lets the broker replace the previous session before the
bridge announces `online` again. On an unexpected power or
Wi-Fi loss, the MQTT broker publishes the retained `offline` Last Will. The
30-second MQTT keepalive gives brief network interruptions time to recover.
The broker can publish the Last Will after about 45 seconds without an MQTT
packet. The bridge also services the MQTT connection while waiting for DNS.
Pausing publishing for an update, disabling MQTT, or
changing MQTT settings sends `offline` before disconnecting. Reconnection sends
`online` and republishes discovery and retained readings. Existing entity unique
IDs and telemetry topics are unchanged.

If the TCP send buffer stays full for 250 ms, the bridge closes the MQTT
connection and retries after five seconds. Detector polling continues, and the
bridge republishes the latest retained readings when it reconnects.
`/bridge.json` records the longest connect, socket status check, keepalive/read,
write and close since boot under `stallDiagnostics.mqttTransport.maxCallMs`.
A failed write also records its duration and socket error in the runtime log.

Topic templating variables:

- `%deviceid%` → lower-case slug of the RadPro device ID.
- `%DeviceId%` → same slug as `%deviceid%` (kept for compatibility).
- `%prefix%` and `%topic%` → inserted into the full topic template to build the final MQTT topic string.

When the base topic contains `%deviceid%` or `%DeviceId%` (the default does), the
bridge holds back all readings, including `bridgeVersion`, until the detector has
answered `GET deviceId`. The held retained readings are published as soon as the
ID is known. Readings therefore always use the detector's topic and never
appear under a temporary `esp32s3-<MAC>` topic first. Only the `availability`
and `detector` topics use the bridge ID. Firmware 1.15.27 and older published early readings
under the bridge ID. If your broker still holds retained messages under
`stat/radpro/esp32s3-<MAC>/` other than `availability` and `detector`, they are stale and can
be deleted. With a fixed base topic such as `radpro/fs5000`, readings are
published immediately.

## 4. Home Assistant Discovery

As soon as the bridge learns the RadPro device ID it emits MQTT Discovery payloads under `homeassistant/<component>/<unique_id>/config`. Home Assistant automatically creates entities for:

- Tube rate (cpm) sensor
- Tube dose-rate sensor
- Pulse count
- Battery voltage & percentage
- Device power state
- Bridge firmware version and detector firmware version (diagnostic sensors)

The discovery device block uses the model the detector reports (for example
`Bosean FS-5000`) and its first word as the manufacturer. Until the detector has
reported its model, the model is the generic `Rad Pro detector` and the
manufacturer is left out. Whenever the detector ID, model or firmware changes,
or you rename the device in the portal or change topics, the bridge sends every
discovery message again (one per second). Home Assistant then updates the device
and its entities in place. To ensure Home Assistant keeps the discovery data:

- Keep MQTT retain enabled (default behaviour on the bridge).
- If you purge retained messages manually, restart the bridge afterward to republish discovery payloads.

### Fixing Missing Entities

If Home Assistant doesn’t show the entities:

1. Confirm the bridge is publishing to the broker (`mosquitto_sub -v -t 'homeassistant/#'`).
2. Ensure the Home Assistant broker has `retain` enabled and that discovery is turned on (`mqtt:` in `configuration.yaml`).
3. Clear stale discovery topics:
   - Delete `homeassistant/radpro_*` retained topics (e.g. via MQTT Explorer).
   - Restart the bridge so it re-sends discovery payloads.

## 5. Using the Data

Once entities appear, you can:

- Display tube rate / dose rate in Lovelace dashboards.
- Trigger automations (e.g., notification if dose rate exceeds a threshold).
- Record long-term statistics using Home Assistant’s Recorder/History.

## Troubleshooting Checklist

| Symptom | Fix |
| --- | --- |
| `MQTT connect failed: -1` or `-2` | Broker unreachable (check host, port, Wi-Fi, firewall rules, VLAN/routing, and Home Assistant add-on network access) |
| `MQTT connect failed: 5` | Bad username/password or anonymous disabled |
| Entities missing after rename | Clear retained `homeassistant/` topics and restart bridge |
| State updates delayed | Lower `readIntervalMs` (>= 500 ms) and ensure broker isn’t rate-limited |

If a desktop MQTT client can connect but the bridge still logs `-1` or `-2`, test from the same Wi-Fi/VLAN as the bridge and check that no firewall rule blocks traffic from the bridge IP to the broker port.

For more detail on the firmware internals, see the “MQTT Publishing” section in the root README.
