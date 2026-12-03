/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

/**
 * Implementation details shared by the DeviceManager*.cpp files. Not part of
 * the DeviceManager interface; do not include from other modules.
 */
namespace DeviceManagerInternal
{
/**
 * RAII guard for DeviceManager's FreeRTOS state mutex. Taking the mutex blocks
 * without timeout (`portMAX_DELAY`); the mutex is not recursive, so a task
 * holding it must not construct a second guard on the same mutex.
 */
class StateLockGuard
{
public:
    /**
     * Takes @p mutex, waiting indefinitely.
     *
     * @param mutex Mutex created with xSemaphoreCreateMutex(); may be null, in
     *              which case the guard does nothing (e.g. allocation failed).
     */
    explicit StateLockGuard(SemaphoreHandle_t mutex)
        : mutex_(mutex),
          locked_(mutex_ && xSemaphoreTake(mutex_, portMAX_DELAY) == pdTRUE)
    {
    }

    /** Releases the mutex if the constructor took it. */
    ~StateLockGuard()
    {
        if (locked_)
        {
            xSemaphoreGive(mutex_);
        }
    }

private:
    SemaphoreHandle_t mutex_;
    bool locked_;
};
} // namespace DeviceManagerInternal
