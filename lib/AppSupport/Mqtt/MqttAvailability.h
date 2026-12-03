// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <Arduino.h>
#include <ArduinoJson.h>

namespace MqttAvailability
{
// Allow brief Wi-Fi interruptions and bounded network waits without dropping
// the broker session. The separate socket timeout still bounds MQTT reads.
constexpr uint16_t kKeepAliveSeconds = 30;
constexpr uint16_t kSocketTimeoutSeconds = 3;

/**
 * Builds the MQTT client ID for this bridge.
 *
 * Every connection publishing this bridge's Last Will must use the same client ID.
 *
 * @param base Configured client ID. Empty uses `radpro-bridge`.
 * @param bridgeId Bridge ID derived from the factory MAC.
 * @return base, followed by `-<bridgeId>` unless base already ends with the
 *         bridge ID.
 */
inline String clientId(String base, const String &bridgeId)
{
    if (!base.length())
    {
        base = "radpro-bridge";
    }
    if (!base.endsWith(bridgeId))
    {
        base += '-';
        base += bridgeId;
    }
    return base;
}

/**
 * Retained payload of the detector topic while no detector is attached.
 *
 * Detector slugs contain only lower-case letters, digits, `-` and `_`
 * (MqttPublisher::makeSlug), so the parentheses keep this marker from ever
 * matching a detector.
 */
constexpr const char *kNoDetectorPayload = "(none)";

/**
 * Expands a bridge-owned status topic.
 *
 * Presence belongs to the bridge, even before a detector ID is known, so
 * `%deviceid%` and `%DeviceId%` expand to the bridge ID instead of the
 * detector ID.
 *
 * @param base Topic template, for example `radpro/%deviceid%`. Trimmed; empty
 *        uses `radpro/%deviceid%`. Trailing slashes are removed.
 * @param pattern Full topic template with `%prefix%` and `%topic%`. Empty uses
 *        `%prefix%/%topic%/`. `%prefix%` expands to `stat`.
 * @param bridgeId Bridge ID derived from the factory MAC.
 * @param leaf Last topic level, for example `availability`. Must not be empty.
 * @return The expanded topic ending in `/<leaf>`.
 */
inline String bridgeTopic(String base, String pattern, const String &bridgeId, const char *leaf)
{
    base.trim();
    if (!base.length())
    {
        base = "radpro/%deviceid%";
    }
    base.replace("%deviceid%", bridgeId);
    base.replace("%DeviceId%", bridgeId);
    while (base.endsWith("/"))
    {
        base.remove(base.length() - 1);
    }
    if (!pattern.length())
    {
        pattern = "%prefix%/%topic%/";
    }
    pattern.replace("%prefix%", "stat");
    pattern.replace("%topic%", base);
    if (!pattern.endsWith("/"))
    {
        pattern += '/';
    }
    return pattern + leaf;
}

/**
 * Builds the availability topic that carries `online` and the `offline` Last Will.
 *
 * @param base Topic template; see bridgeTopic().
 * @param pattern Full topic template; see bridgeTopic().
 * @param bridgeId Bridge ID derived from the factory MAC.
 * @return The expanded topic ending in `/availability`.
 */
inline String topic(const String &base, const String &pattern, const String &bridgeId)
{
    return bridgeTopic(base, pattern, bridgeId, "availability");
}

/**
 * Builds the retained topic that names the detector currently attached to the
 * bridge.
 *
 * The bridge keeps one discovery device per detector ID. Without this topic,
 * every detector the bridge has ever announced would follow the bridge's
 * `online` status and keep showing its last retained readings after it was
 * unplugged or replaced.
 *
 * @param base Topic template; see bridgeTopic().
 * @param pattern Full topic template; see bridgeTopic().
 * @param bridgeId Bridge ID derived from the factory MAC.
 * @return The expanded topic ending in `/detector`.
 */
inline String detectorTopic(const String &base, const String &pattern, const String &bridgeId)
{
    return bridgeTopic(base, pattern, bridgeId, "detector");
}

/**
 * Returns the retained payload for the detector topic.
 *
 * @param attached Whether a detector is attached and has reported its ID since
 *        it was attached.
 * @param detectorSlug Slug of the detector ID. Empty while unknown.
 * @return detectorSlug when attached and known, otherwise kNoDetectorPayload.
 */
inline String detectorPayload(bool attached, const String &detectorSlug)
{
    if (attached && detectorSlug.length())
    {
        return detectorSlug;
    }
    return String(kNoDetectorPayload);
}

/**
 * Builds the Home Assistant availability template for one detector.
 *
 * Home Assistant renders the template with the detector topic payload as
 * `value` and compares the result with the default payloads `online` and
 * `offline`. Any other detector ID, and kNoDetectorPayload, therefore marks
 * the entity unavailable instead of being ignored.
 *
 * @param detectorSlug Slug of the detector ID. Contains only characters that
 *        are safe inside a single-quoted Jinja string literal.
 * @return Jinja template rendering `online` or `offline`.
 */
inline String detectorValueTemplate(const String &detectorSlug)
{
    String tpl = "{{ 'online' if value == '";
    tpl += detectorSlug;
    tpl += "' else 'offline' }}";
    return tpl;
}

/**
 * Adds the Home Assistant availability fields to a discovery payload.
 *
 * An entity is available only while both topics say so
 * (`availability_mode: all`): the bridge is connected to the broker, and the
 * detector topic names this entity's detector. Until Home Assistant has
 * received a payload on a topic it treats that topic as unavailable.
 *
 * @param doc Discovery document to extend in place.
 * @param availabilityTopic Topic returned by topic().
 * @param detectorAvailabilityTopic Topic returned by detectorTopic().
 * @param detectorSlug Slug of the detector the entity belongs to.
 */
inline void appendDiscovery(JsonDocument &doc,
                            const String &availabilityTopic,
                            const String &detectorAvailabilityTopic,
                            const String &detectorSlug)
{
    doc["availability_mode"] = "all";
    JsonArray availability = doc["availability"].to<JsonArray>();
    JsonObject bridge = availability.add<JsonObject>();
    bridge["topic"] = availabilityTopic;
    bridge["payload_available"] = "online";
    bridge["payload_not_available"] = "offline";
    JsonObject detector = availability.add<JsonObject>();
    detector["topic"] = detectorAvailabilityTopic;
    detector["value_template"] = detectorValueTemplate(detectorSlug);
}
}
