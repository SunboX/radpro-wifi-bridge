/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <vector>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

/** One completed (or, in copies, the pending) log line. */
struct DebugLogEntry
{
    uint32_t id;  ///< Monotonic line ID, starting at 1.
    String text;  ///< Line text including its time prefix, without line ending.
};

/**
 * Serial log stream that also keeps the latest lines for the web log viewer.
 *
 * Every line on the serial port gets a UTC time prefix once the clock is set,
 * or an uptime prefix before that. Writes and reads of the line history are
 * serialized by a FreeRTOS mutex, so any task may log.
 */
class DebugLogStream : public Stream
{
public:
    /**
     * Wraps a serial port. Does not start it; call begin().
     *
     * @param serial Port that receives all output. Not owned, must outlive
     *        the stream.
     * @param maxEntries Number of completed lines kept. 0 is treated as 1.
     */
    DebugLogStream(HardwareSerial &serial, size_t maxEntries = 400);

    /** Deletes the mutex. No task may log any more. */
    ~DebugLogStream();

    /**
     * Starts the serial port with the default frame format.
     *
     * @param baud Baud rate in bit/s.
     */
    void begin(unsigned long baud);

    /**
     * Starts the serial port.
     *
     * @param baud Baud rate in bit/s.
     * @param config Arduino-ESP32 frame format, for example SERIAL_8N1.
     */
    void begin(unsigned long baud, uint32_t config);

    /** Stops the serial port. The line history is kept. */
    void end();

    /**
     * Forwards to the serial port.
     *
     * @return Number of bytes available to read.
     */
    int available() override;

    /**
     * Forwards to the serial port.
     *
     * @return Next received byte, or -1 when none is available.
     */
    int read() override;

    /**
     * Forwards to the serial port.
     *
     * @return Next received byte without removing it, or -1 when none is available.
     */
    int peek() override;

    /** Waits until the serial port has sent its transmit buffer. */
    void flush() override;

    /**
     * Writes one byte; see write(const uint8_t *, size_t).
     *
     * @param ch Byte to write.
     * @return 1 when written, 0 otherwise.
     */
    size_t write(uint8_t ch) override;

    /**
     * Writes bytes to the serial port and records them in the line history.
     *
     * Prints the time prefix at the start of each line. `\r` is dropped from
     * the history. A history line that reaches 320 characters, prefix
     * included, continues in a new entry with the same prefix. Only bytes the
     * port accepted are recorded. Waits for the mutex without a timeout and
     * blocks while the serial driver's transmit buffer is full. Without a
     * mutex the bytes go to the port unprefixed and unrecorded.
     *
     * @param buffer Bytes to write. Not owned.
     * @param size Number of bytes.
     * @return Number of bytes the serial port accepted.
     */
    size_t write(const uint8_t *buffer, size_t size) override;
    using Print::write;

    /**
     * Copies the line history, oldest first, plus the unfinished current line.
     *
     * The unfinished line carries the ID it will get when completed. Waits for
     * the mutex without a timeout.
     *
     * @param out Replaced with the copy; empty when the mutex is missing.
     */
    void copyEntries(std::vector<DebugLogEntry> &out) const;

    /**
     * Returns the ID of the newest line, including an unfinished one.
     *
     * @return Newest line ID, or 0 when nothing was logged yet.
     */
    uint32_t latestId() const;

    /**
     * Returns the number of lines copyEntries() would return.
     *
     * @return Stored lines plus 1 when a line is unfinished.
     */
    size_t entryCount() const;

    /**
     * Returns the history capacity.
     *
     * @return Maximum number of completed lines kept.
     */
    size_t maxEntries() const { return maxEntries_; }

private:
    /** Prints and remembers the time prefix for a new line. Mutex held. */
    void startLineLocked();

    /**
     * Adds one character to the current line and completes it on `\n` or at
     * the length limit. Mutex held.
     *
     * @param c Character written to the port.
     */
    void appendCharLocked(char c);

    /**
     * Appends a completed line and drops the oldest beyond maxEntries_. Mutex held.
     *
     * @param line Line text including its prefix.
     */
    void pushLineLocked(const String &line);

    HardwareSerial &serial_;
    size_t maxEntries_;
    String currentLine_;
    String linePrefix_;
    bool atLineStart_ = true;
    std::vector<DebugLogEntry> entries_;
    uint32_t nextId_;
    SemaphoreHandle_t mutex_;
};
