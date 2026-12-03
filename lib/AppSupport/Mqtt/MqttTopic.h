// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <Arduino.h>

namespace MqttTopic
{
// Base topic used when the portal setting is empty or only whitespace.
constexpr const char *kDefaultBaseTemplate = "radpro/%deviceid%";

/**
 * Applies the default to a configured base topic template.
 *
 * @param baseTemplate Base topic template from the portal. May be empty.
 * @return The trimmed template, or kDefaultBaseTemplate when it is empty.
 */
inline String effectiveTemplate(String baseTemplate)
{
    baseTemplate.trim();
    if (!baseTemplate.length())
    {
        baseTemplate = kDefaultBaseTemplate;
    }
    return baseTemplate;
}

/**
 * Tells whether a base topic template contains the detector ID.
 *
 * Telemetry for such a template has no final topic until the detector has
 * answered `GET deviceId`. Publishing it earlier would put readings under a
 * provisional topic that changes once the ID arrives.
 *
 * @param baseTemplate Base topic template from the portal. May be empty, which
 *        selects kDefaultBaseTemplate.
 * @return true when the template uses `%deviceid%` or `%DeviceId%`.
 */
inline bool needsDetectorId(const String &baseTemplate)
{
    const String effective = effectiveTemplate(baseTemplate);
    return effective.indexOf("%deviceid%") >= 0 || effective.indexOf("%DeviceId%") >= 0;
}

/**
 * Resolves a base topic template to the topic inserted for `%topic%`.
 *
 * @param baseTemplate Base topic template from the portal. May be empty, which
 *        selects kDefaultBaseTemplate.
 * @param id Topic-safe ID that replaces `%deviceid%` and `%DeviceId%`.
 * @return The resolved base topic without trailing slashes.
 */
inline String resolveBase(const String &baseTemplate, const String &id)
{
    String base = effectiveTemplate(baseTemplate);
    base.replace("%deviceid%", id);
    base.replace("%DeviceId%", id);
    while (base.endsWith("/"))
    {
        base.remove(base.length() - 1);
    }
    return base;
}
} // namespace MqttTopic
