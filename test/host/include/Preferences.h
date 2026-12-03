/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

#include "Arduino.h"

/**
 * Host stand-in for the Arduino-ESP32 `Preferences` NVS wrapper.
 *
 * All instances share one in-memory store keyed by "namespace:key", so values persist across instances
 * like real NVS until the test process exits. Differences from the real class:
 * - begin() always succeeds, and end() does not close the handle; get/put keep working afterwards.
 * - Values are stored as text, so floats keep only six decimal places (`std::to_string`) instead of the
 *   exact 4-byte value, and reading a key with a different type than it was written parses that text
 *   instead of failing.
 * - Key length (15 characters in NVS) and namespace size limits are not enforced.
 */
class Preferences
{
public:
    /**
     * Stands in for `Preferences::begin()`.
     * @param name Namespace for later keys; nullptr selects the empty namespace.
     * @param readOnly True makes every put* call fail with 0.
     * @return Always true.
     */
    bool begin(const char *name, bool readOnly = false)
    {
        namespace_ = name ? name : "";
        readOnly_ = readOnly;
        return true;
    }

    /** Stands in for `Preferences::end()`; does nothing, the namespace stays selected. */
    void end() {}

    /**
     * Stands in for `Preferences::getString()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param defaultValue Value returned when the key is missing.
     * @return Stored text, or @p defaultValue.
     */
    String getString(const char *key, const String &defaultValue = String()) const
    {
        const auto it = store_.find(scopedKey(key));
        return it == store_.end() ? defaultValue : String(it->second);
    }

    /**
     * Stands in for `Preferences::getBool()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param defaultValue Value returned when the key is missing.
     * @return True when the stored text is "1", false for any other stored text, or @p defaultValue.
     */
    bool getBool(const char *key, bool defaultValue = false) const
    {
        const auto it = store_.find(scopedKey(key));
        return it == store_.end() ? defaultValue : it->second == "1";
    }

    /**
     * Stands in for `Preferences::getUShort()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param defaultValue Value returned when the key is missing.
     * @return Stored value truncated to 16 bits, or @p defaultValue. Throws if the stored text is not numeric.
     */
    uint16_t getUShort(const char *key, uint16_t defaultValue = 0) const
    {
        const auto it = store_.find(scopedKey(key));
        return it == store_.end() ? defaultValue : static_cast<uint16_t>(std::stoul(it->second));
    }

    /**
     * Stands in for `Preferences::getUInt()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param defaultValue Value returned when the key is missing.
     * @return Stored value truncated to 32 bits, or @p defaultValue. Throws if the stored text is not numeric.
     */
    uint32_t getUInt(const char *key, uint32_t defaultValue = 0) const
    {
        const auto it = store_.find(scopedKey(key));
        return it == store_.end() ? defaultValue : static_cast<uint32_t>(std::stoul(it->second));
    }

    /**
     * Stands in for `Preferences::getFloat()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param defaultValue Value returned when the key is missing.
     * @return Stored value parsed from its six-decimal text form, or @p defaultValue.
     */
    float getFloat(const char *key, float defaultValue = 0.0f) const
    {
        const auto it = store_.find(scopedKey(key));
        return it == store_.end() ? defaultValue : std::stof(it->second);
    }

    /**
     * Stands in for `Preferences::putString()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param value Text to store.
     * @return Length of @p value, or 0 when opened read-only.
     */
    size_t putString(const char *key, const String &value)
    {
        if (readOnly_)
        {
            return 0;
        }
        store_[scopedKey(key)] = value.c_str();
        return value.length();
    }

    /**
     * Stands in for `Preferences::putBool()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param value Flag to store as "1" or "0".
     * @return 1, or 0 when opened read-only.
     */
    size_t putBool(const char *key, bool value)
    {
        if (readOnly_)
        {
            return 0;
        }
        store_[scopedKey(key)] = value ? "1" : "0";
        return 1;
    }

    /**
     * Stands in for `Preferences::putUShort()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param value Number to store.
     * @return 2 (bytes), or 0 when opened read-only.
     */
    size_t putUShort(const char *key, uint16_t value)
    {
        if (readOnly_)
        {
            return 0;
        }
        store_[scopedKey(key)] = std::to_string(value);
        return sizeof(value);
    }

    /**
     * Stands in for `Preferences::putUInt()`.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param value Number to store.
     * @return 4 (bytes), or 0 when opened read-only.
     */
    size_t putUInt(const char *key, uint32_t value)
    {
        if (readOnly_)
        {
            return 0;
        }
        store_[scopedKey(key)] = std::to_string(value);
        return sizeof(value);
    }

    /**
     * Stands in for `Preferences::putFloat()`. Stores `std::to_string(value)`, which rounds to six decimal
     * places, unlike the exact binary value the real class writes.
     * @param key Key within the current namespace; nullptr is treated as "".
     * @param value Number to store.
     * @return 4 (bytes), or 0 when opened read-only.
     */
    size_t putFloat(const char *key, float value)
    {
        if (readOnly_)
        {
            return 0;
        }
        store_[scopedKey(key)] = std::to_string(value);
        return sizeof(value);
    }

private:
    /**
     * Builds the store key for the current namespace.
     * @param key Key name; nullptr is treated as "".
     * @return "namespace:key".
     */
    std::string scopedKey(const char *key) const
    {
        return namespace_ + ":" + (key ? key : "");
    }

    /** Process-wide store shared by all instances, emulating persistent NVS. */
    inline static std::unordered_map<std::string, std::string> store_{};
    std::string namespace_;
    bool readOnly_ = false;
};
