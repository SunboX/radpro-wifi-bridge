// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "Arduino.h"

/** Host stand-in for the Arduino-ESP32 FS `File` handle. Always represents a file that failed to open. */
struct File
{
    /**
     * Reports whether the file is open.
     * @return Always false, so code under test takes its "file missing" path.
     */
    explicit operator bool() const { return false; }
    /**
     * Stands in for `Stream::readString()`.
     * @return Always an empty string.
     */
    String readString() { return {}; }
    /** Does nothing; there is no underlying file to close. */
    void close() {}
};

/** Host stand-in for the Arduino-ESP32 `LittleFSFS` filesystem. Contains no files. */
struct LittleFSClass
{
    /**
     * Stands in for `FS::open(path, mode)`. Ignores both arguments.
     * @return A closed File; every open fails on the host.
     */
    File open(const char *, const char *) { return {}; }
};

/** Global filesystem instance, matching the real `LittleFS` object. */
inline LittleFSClass LittleFS;
