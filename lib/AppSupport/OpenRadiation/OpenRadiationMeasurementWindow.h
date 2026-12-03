/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>

namespace OpenRadiationMeasurementWindow
{
struct MeasurementWindowState
{
    String startTime;
    String startPulseCount;
};

/**
 * Checks whether a measurement window has been started.
 *
 * @param state Window state.
 * @return true if a start time is recorded.
 */
inline bool hasMeasurementWindow(const MeasurementWindowState &state)
{
    return state.startTime.length() > 0;
}

/**
 * Starts a window only if none is active, keeping an existing start.
 *
 * @param state Window state updated in place.
 * @param startTime ISO 8601 UTC start time; an empty value is ignored.
 * @param startPulseCount Tube pulse count at the start; may be empty.
 */
inline void armMeasurementWindow(MeasurementWindowState &state,
                                 const String &startTime,
                                 const String &startPulseCount)
{
    if (state.startTime.length() || !startTime.length())
    {
        return;
    }
    state.startTime = startTime;
    state.startPulseCount = startPulseCount;
}

/**
 * Ends the current window.
 *
 * @param state Window state; both fields are cleared.
 */
inline void clearMeasurementWindow(MeasurementWindowState &state)
{
    state.startTime = String();
    state.startPulseCount = String();
}

/**
 * Starts a new window, replacing any active one.
 *
 * @param state Window state updated in place.
 * @param startTime ISO 8601 UTC start time; an empty value clears the window.
 * @param startPulseCount Tube pulse count at the start; may be empty.
 */
inline void replaceMeasurementWindow(MeasurementWindowState &state,
                                     const String &startTime,
                                     const String &startPulseCount)
{
    if (!startTime.length())
    {
        clearMeasurementWindow(state);
        return;
    }

    state.startTime = startTime;
    state.startPulseCount = startPulseCount;
}
} // namespace OpenRadiationMeasurementWindow
