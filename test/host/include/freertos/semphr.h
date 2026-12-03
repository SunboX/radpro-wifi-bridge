/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include "freertos/FreeRTOS.h"

/** Opaque semaphore handle, as in FreeRTOS. */
using SemaphoreHandle_t = void *;

/**
 * Stands in for the FreeRTOS `xSemaphoreCreateMutex()`. Allocates nothing.
 * @return A fixed non-null dummy handle; creation never fails on the host.
 */
inline SemaphoreHandle_t xSemaphoreCreateMutex()
{
    return reinterpret_cast<SemaphoreHandle_t>(0x1);
}

/**
 * Stands in for the FreeRTOS `xSemaphoreTake(handle, ticksToWait)`. Ignores both arguments.
 *
 * Never blocks and never times out, and provides no mutual exclusion, so tests cannot exercise the
 * timeout or contention paths of the code under test.
 * @return Always pdTRUE.
 */
inline int xSemaphoreTake(SemaphoreHandle_t, TickType_t)
{
    return pdTRUE;
}

/** Stands in for the FreeRTOS `xSemaphoreGive()`. Does nothing; the real call returns a status. */
inline void xSemaphoreGive(SemaphoreHandle_t)
{
}

/** Stands in for the FreeRTOS `vSemaphoreDelete()`. Does nothing. */
inline void vSemaphoreDelete(SemaphoreHandle_t)
{
}
