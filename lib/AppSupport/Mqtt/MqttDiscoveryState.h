// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <Arduino.h>
#include <cstddef>

/**
 * Tracks how far the Home Assistant discovery messages have been published.
 *
 * Discovery goes out as the bridge version entity followed by one message per
 * detector entity. Every message carries the device block (name, model,
 * manufacturer, firmware). Home Assistant ignores a discovery message that is
 * identical to the last one it received for that entity, so when the device
 * block changes, every message must be sent again. Otherwise the entities sent
 * before the change keep the old device block and can leave it in the device
 * registry. restart() is the only way to start over and always rewinds all of
 * the progress at once.
 *
 * Not thread-safe. Owned and used by MqttPublisher on the main loop.
 */
class MqttDiscoveryProgress
{
public:
    /**
     * Starts discovery over: the bridge version entity, then every detector
     * entity from the first one.
     */
    void restart()
    {
        complete_ = false;
        versionDone_ = false;
        nextEntity_ = 0;
    }

    /**
     * Requests the bridge version entity again without resending the detector
     * entities. Used when only the bridge firmware version changed.
     */
    void restartVersion()
    {
        complete_ = false;
        versionDone_ = false;
    }

    /** @return true when every discovery message has been published. */
    bool complete() const
    {
        return complete_;
    }

    /** @return true when the bridge version entity has been published. */
    bool versionDone() const
    {
        return versionDone_;
    }

    /** Records that the bridge version entity has been published. */
    void markVersionDone()
    {
        versionDone_ = true;
    }

    /**
     * Returns the detector entity to publish next.
     *
     * @param entityCount Number of detector entities.
     * @return Index of the next entity, or entityCount when all are published.
     */
    size_t nextEntity(size_t entityCount) const
    {
        return nextEntity_ < entityCount ? nextEntity_ : entityCount;
    }

    /**
     * Records that the next detector entity has been published.
     *
     * @param entityCount Number of detector entities. Discovery is complete
     *        once this many entities and the version entity are published.
     */
    void advance(size_t entityCount)
    {
        if (nextEntity_ < entityCount)
        {
            ++nextEntity_;
        }
        finishIfDone(entityCount);
    }

    /**
     * Marks discovery complete when the version entity and every detector
     * entity are published.
     *
     * @param entityCount Number of detector entities.
     */
    void finishIfDone(size_t entityCount)
    {
        if (versionDone_ && nextEntity_ >= entityCount)
        {
            complete_ = true;
        }
    }

private:
    bool complete_ = false;
    bool versionDone_ = false;
    size_t nextEntity_ = 0;
};

namespace MqttDiscoveryDevice
{
// Device name while neither a portal name, a model nor a detector ID is known.
constexpr const char *kFallbackName = "RadPro WiFi Bridge";
// Device model while the detector has not reported one. Names no detector type.
constexpr const char *kFallbackModel = "Rad Pro detector";

/**
 * Returns the model for the discovery device block.
 *
 * @param detectorModel Model from the detector's `GET deviceId` reply, for
 *        example `Bosean FS-5000`. Empty while unknown.
 * @return The detector model, or kFallbackModel while it is unknown.
 */
inline String model(const String &detectorModel)
{
    return detectorModel.length() ? detectorModel : String(kFallbackModel);
}

/**
 * Returns the manufacturer for the discovery device block.
 *
 * Rad Pro reports the model as `<manufacturer> <model>`, for example
 * `FNIRSI GC-01 (APM32F103CB)`, so the manufacturer is the first word.
 *
 * @param detectorModel Model from the detector. Empty while unknown.
 * @return The first word of the model, or an empty string when the model is
 *         unknown or has no space. Callers omit the field when it is empty.
 */
inline String manufacturer(const String &detectorModel)
{
    const int space = detectorModel.indexOf(' ');
    return space > 0 ? detectorModel.substring(0, space) : String();
}

/**
 * Returns the name for the discovery device block.
 *
 * @param configuredName Device name from the portal. Empty when not set.
 * @param detectorModel Model from the detector. Empty while unknown.
 * @param detectorId Detector ID. Empty while unknown.
 * @return The first non-empty of the portal name, model and detector ID, or
 *         kFallbackName.
 */
inline String name(const String &configuredName, const String &detectorModel, const String &detectorId)
{
    if (configuredName.length())
    {
        return configuredName;
    }
    if (detectorModel.length())
    {
        return detectorModel;
    }
    if (detectorId.length())
    {
        return detectorId;
    }
    return String(kFallbackName);
}
} // namespace MqttDiscoveryDevice
