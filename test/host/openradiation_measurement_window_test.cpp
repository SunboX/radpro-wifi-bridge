// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <string>

#include "OpenRadiation/OpenRadiationMeasurementWindow.h"

using OpenRadiationMeasurementWindow::MeasurementWindowState;
using OpenRadiationMeasurementWindow::armMeasurementWindow;
using OpenRadiationMeasurementWindow::clearMeasurementWindow;
using OpenRadiationMeasurementWindow::hasMeasurementWindow;
using OpenRadiationMeasurementWindow::replaceMeasurementWindow;

namespace
{
/** Arming twice keeps the start time and pulse count of the first window. */
void testArmCapturesOnlyTheFirstQueuedWindow()
{
    MeasurementWindowState state;
    armMeasurementWindow(state, "2026-04-17T18:10:00Z", "100");
    armMeasurementWindow(state, "2026-04-17T18:11:00Z", "142");

    assert(std::string(state.startTime.c_str()) == "2026-04-17T18:10:00Z");
    assert(std::string(state.startPulseCount.c_str()) == "100");
}

/** Clearing removes the window and its start pulse count. */
void testClearResetsTheWindow()
{
    MeasurementWindowState state;
    armMeasurementWindow(state, "2026-04-17T18:10:00Z", "100");
    clearMeasurementWindow(state);

    assert(!hasMeasurementWindow(state));
    assert(std::string(state.startPulseCount.c_str()).empty());
}

/** An empty start timestamp does not arm a window. */
void testEmptyTimestampDoesNotArmTheWindow()
{
    MeasurementWindowState state;
    armMeasurementWindow(state, "", "100");
    assert(!hasMeasurementWindow(state));
}

/** replaceMeasurementWindow() overwrites an armed window with the new start values. */
void testReplaceRefreshesQueuedMeasurementWindow()
{
    MeasurementWindowState state;
    armMeasurementWindow(state, "2026-04-17T18:10:00Z", "100");

    replaceMeasurementWindow(state, "2026-04-17T18:11:00Z", "142");

    assert(std::string(state.startTime.c_str()) == "2026-04-17T18:11:00Z");
    assert(std::string(state.startPulseCount.c_str()) == "142");
}

/** Replacing with an empty timestamp clears the stale window instead of keeping it. */
void testReplaceClearsStaleWindowWhenTimestampIsMissing()
{
    MeasurementWindowState state;
    armMeasurementWindow(state, "2026-04-17T18:10:00Z", "100");

    replaceMeasurementWindow(state, "", "142");

    assert(!hasMeasurementWindow(state));
    assert(std::string(state.startPulseCount.c_str()).empty());
}
} // namespace

/**
 * Runs the OpenRadiation measurement window tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testArmCapturesOnlyTheFirstQueuedWindow();
    testClearResetsTheWindow();
    testEmptyTimestampDoesNotArmTheWindow();
    testReplaceRefreshesQueuedMeasurementWindow();
    testReplaceClearsStaleWindowWhenTimestampIsMissing();
    std::cout << "openradiation measurement window tests passed\n";
    return 0;
}
