// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <array>
#include <utility>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include "DeviceManager.h"

/**
 * Bounded hand-over of detector command results to the MQTT publisher.
 *
 * USB responses arrive on the CDC task. PubSubClient belongs to the main loop.
 * Holds at most one value per command type and at most kCapacity types. All
 * access is serialized by a FreeRTOS mutex.
 */
class MqttCommandQueue
{
public:
    /** One queued command result. */
    struct Result
    {
        DeviceManager::CommandType type = DeviceManager::CommandType::Generic; ///< Command the value belongs to.
        String value;                                                           ///< Reply value.
    };
    /** Maximum number of distinct command types held at once. */
    static constexpr size_t kCapacity = 32;

    /** Creates an empty queue and its mutex. If the mutex cannot be allocated, push() drops and pop() returns nothing. */
    MqttCommandQueue() : mutex_(xSemaphoreCreateMutex()) {}

    /** Deletes the mutex. No other task may use the queue any more. */
    ~MqttCommandQueue()
    {
        if (mutex_)
        {
            vSemaphoreDelete(mutex_);
        }
    }
    MqttCommandQueue(const MqttCommandQueue &) = delete;
    MqttCommandQueue &operator=(const MqttCommandQueue &) = delete;

    /**
     * Queues a result, replacing a queued value of the same type in place.
     *
     * A new type is dropped when kCapacity types are already queued. Callable
     * from any task. Waits for the mutex without a timeout; the holder only
     * copies or moves Strings.
     *
     * @param type Command the value belongs to.
     * @param value Reply value. Copied.
     */
    void push(DeviceManager::CommandType type, const String &value)
    {
        if (!mutex_ || xSemaphoreTake(mutex_, portMAX_DELAY) != pdTRUE)
        {
            return;
        }
        for (size_t i = 0; i < count_; ++i)
        {
            if (pending_[i].type == type)
            {
                pending_[i].value = value;
                xSemaphoreGive(mutex_);
                return;
            }
        }
        if (count_ < kCapacity)
        {
            pending_[count_].type = type;
            pending_[count_++].value = value;
        }
        xSemaphoreGive(mutex_);
    }

    /**
     * Removes the oldest queued type with its latest value.
     *
     * Callable from any task. Waits for the mutex without a timeout.
     *
     * @param result Receives the result. Unchanged when the queue is empty.
     * @return true when a result was removed, false when the queue is empty or
     *         has no mutex.
     */
    bool pop(Result &result)
    {
        if (!mutex_ || xSemaphoreTake(mutex_, portMAX_DELAY) != pdTRUE)
        {
            return false;
        }
        const bool haveResult = count_ > 0;
        if (haveResult)
        {
            result = std::move(pending_[0]);
            for (size_t i = 1; i < count_; ++i)
            {
                pending_[i - 1] = std::move(pending_[i]);
            }
            pending_[--count_] = Result{};
        }
        xSemaphoreGive(mutex_);
        return haveResult;
    }

private:
    SemaphoreHandle_t mutex_;
    std::array<Result, kCapacity> pending_;
    size_t count_ = 0;
};
