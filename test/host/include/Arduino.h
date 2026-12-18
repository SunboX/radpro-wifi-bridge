/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <sstream>
#include <string>

/**
 * Host stand-in for the Arduino-ESP32 `String` class (WString.h), backed by `std::string`.
 *
 * Implements only the members the firmware under test uses. Out-of-range `operator[]` access is not
 * guarded like the real class, and the numeric constructors and parsers use the C++ standard library
 * instead of the Arduino `dtostrf()`/`atol()` helpers, as noted per member.
 */
class String
{
public:
    /** Creates an empty string. */
    String() = default;

    /**
     * Copies a C string, like the real `String(const char *)`.
     * @param value NUL-terminated text; nullptr yields an empty string.
     */
    String(const char *value) : value_(value ? value : "") {}

    /**
     * Copies a `std::string`. Host-only convenience; the real class has no such constructor.
     * @param value Text to copy.
     */
    String(const std::string &value) : value_(value) {}

    /**
     * Creates a one-character string, like the real `String(char)`.
     * @param value Character to store.
     */
    String(char value) : value_(1, value) {}

    /**
     * Formats a signed integer in decimal, like the real `String(int)` with base 10.
     * @param value Number to format.
     */
    String(int value) : value_(std::to_string(value)) {}

    /**
     * Formats an unsigned integer in decimal, like the real `String(unsigned int)` with base 10.
     * @param value Number to format.
     */
    String(unsigned int value) : value_(std::to_string(value)) {}

    /**
     * Formats a signed long in decimal, like the real `String(long)` with base 10.
     * @param value Number to format.
     */
    String(long value) : value_(std::to_string(value)) {}

    /**
     * Formats an unsigned long in decimal, like the real `String(unsigned long)` with base 10.
     * @param value Number to format.
     */
    String(unsigned long value) : value_(std::to_string(value)) {}

    /**
     * Formats a float with the default `std::ostream` precision (six significant digits).
     *
     * Differs from the real `explicit String(float, unsigned int decimalPlaces = 2)`, which always prints
     * two decimal places when no precision is given and is not an implicit conversion.
     * @param value Number to format.
     */
    String(float value)
    {
        std::ostringstream stream;
        stream << value;
        value_ = stream.str();
    }

    /**
     * Formats a float with a fixed number of decimal places, like the real `String(float, unsigned int)`.
     * @param value Number to format.
     * @param decimals Digits after the decimal point.
     */
    String(float value, unsigned int decimals)
    {
        std::ostringstream stream;
        stream << std::fixed << std::setprecision(static_cast<int>(decimals)) << value;
        value_ = stream.str();
    }

    /**
     * Formats a double with the default `std::ostream` precision (six significant digits).
     *
     * Differs from the real `explicit String(double, unsigned int decimalPlaces = 2)`, which always prints
     * two decimal places when no precision is given and is not an implicit conversion.
     * @param value Number to format.
     */
    String(double value)
    {
        std::ostringstream stream;
        stream << value;
        value_ = stream.str();
    }

    /**
     * Formats a double with a fixed number of decimal places, like the real `String(double, unsigned int)`.
     * @param value Number to format.
     * @param decimals Digits after the decimal point.
     */
    String(double value, unsigned int decimals)
    {
        std::ostringstream stream;
        stream << std::fixed << std::setprecision(static_cast<int>(decimals)) << value;
        value_ = stream.str();
    }

    /**
     * Appends a C string, like the real `String::operator+=(const char *)`.
     * @param value NUL-terminated text; nullptr appends nothing.
     * @return This string.
     */
    String &operator+=(const char *value)
    {
        value_ += value ? value : "";
        return *this;
    }

    /**
     * Appends another string, like the real `String::operator+=(const String &)`.
     * @param value Text to append.
     * @return This string.
     */
    String &operator+=(const String &value)
    {
        value_ += value.value_;
        return *this;
    }

    /**
     * Appends one character, like the real `String::operator+=(char)`.
     * @param value Character to append.
     * @return This string.
     */
    String &operator+=(char value)
    {
        value_ += value;
        return *this;
    }

    /**
     * Checks for a prefix, like the real `String::startsWith()`.
     * @param prefix NUL-terminated prefix; nullptr never matches.
     * @return True when this string begins with @p prefix.
     */
    bool startsWith(const char *prefix) const
    {
        if (!prefix)
        {
            return false;
        }
        size_t len = std::strlen(prefix);
        return value_.size() >= len && value_.compare(0, len, prefix) == 0;
    }

    /**
     * Compares case-insensitively (ASCII `tolower`), like the real `String::equalsIgnoreCase()`.
     * @param other NUL-terminated text; nullptr never matches.
     * @return True when both strings have the same length and differ only in letter case.
     */
    bool equalsIgnoreCase(const char *other) const
    {
        if (!other)
        {
            return false;
        }
        const size_t otherLen = std::strlen(other);
        if (value_.size() != otherLen)
        {
            return false;
        }
        for (size_t i = 0; i < otherLen; ++i)
        {
            if (std::tolower(static_cast<unsigned char>(value_[i])) !=
                std::tolower(static_cast<unsigned char>(other[i])))
            {
                return false;
            }
        }
        return true;
    }

    /**
     * Compares case-insensitively with another string.
     * @param other Text to compare with.
     * @return True when both strings differ only in letter case.
     */
    bool equalsIgnoreCase(const String &other) const
    {
        return equalsIgnoreCase(other.c_str());
    }

    /**
     * Checks for a suffix, like the real `String::endsWith()`.
     * @param suffix NUL-terminated suffix; nullptr is treated as the empty suffix and always matches.
     * @return True when this string ends with @p suffix.
     */
    bool endsWith(const char *suffix) const
    {
        const std::string tail(suffix ? suffix : "");
        return value_.size() >= tail.size() &&
               value_.compare(value_.size() - tail.size(), tail.size(), tail) == 0;
    }

    /**
     * Checks for a suffix given as a string.
     * @param suffix Suffix to look for.
     * @return True when this string ends with @p suffix.
     */
    bool endsWith(const String &suffix) const
    {
        return endsWith(suffix.c_str());
    }

    /**
     * Truncates the string at @p index, like the real one-argument `String::remove()`.
     * @param index First character to drop; an index at or past the end leaves the string unchanged.
     */
    void remove(size_t index)
    {
        if (index < value_.size())
        {
            value_.erase(index);
        }
    }

    /**
     * Replaces every occurrence of @p from with @p to, like the real `String::replace()`.
     * @param from NUL-terminated text to find; nullptr or an empty needle leaves the string unchanged.
     * @param to Replacement text. Replaced text is not scanned again.
     */
    void replace(const char *from, const String &to)
    {
        const std::string needle(from ? from : "");
        if (needle.empty())
        {
            return;
        }
        size_t offset = 0;
        while ((offset = value_.find(needle, offset)) != std::string::npos)
        {
            value_.replace(offset, needle.size(), to.value_);
            offset += to.value_.size();
        }
    }

    /** Removes leading and trailing whitespace (`isspace`), like the real `String::trim()`. */
    void trim()
    {
        /**
         * Tests whether a character is not whitespace.
         * @param ch Character to test.
         * @return True when @p ch is not whitespace.
         */
        auto notSpace = [](unsigned char ch) { return !std::isspace(ch); };
        auto begin = std::find_if(value_.begin(), value_.end(), notSpace);
        auto end = std::find_if(value_.rbegin(), value_.rend(), notSpace).base();
        if (begin >= end)
        {
            value_.clear();
            return;
        }
        value_ = std::string(begin, end);
    }

    /**
     * Returns the length, like the real `String::length()`.
     * @return Number of characters, excluding the terminator.
     */
    size_t length() const
    {
        return value_.size();
    }

    /** Empties the string, like the real `String::clear()`. */
    void clear()
    {
        value_.clear();
    }

    /**
     * Reads one character.
     *
     * Unlike the real `String::operator[] const`, which returns 0 for an out-of-range index, this shim
     * does not check the bounds; an index past the terminator is undefined behavior.
     * @param index Zero-based position.
     * @return Character at @p index, or the terminator when @p index equals length().
     */
    char operator[](size_t index) const
    {
        return value_[index];
    }

    /**
     * Finds a character, like the real `String::indexOf(char, unsigned int)`.
     * @param needle Character to find.
     * @param from First position to search.
     * @return Zero-based position, or -1 when not found.
     */
    int indexOf(char needle, size_t from = 0) const
    {
        size_t pos = value_.find(needle, from);
        return pos == std::string::npos ? -1 : static_cast<int>(pos);
    }

    /**
     * Finds a substring, like the real `String::indexOf(const String &, unsigned int)`.
     * @param needle NUL-terminated text to find; nullptr returns -1.
     * @param from First position to search.
     * @return Zero-based position, or -1 when not found.
     */
    int indexOf(const char *needle, size_t from = 0) const
    {
        if (!needle)
        {
            return -1;
        }
        size_t pos = value_.find(needle, from);
        return pos == std::string::npos ? -1 : static_cast<int>(pos);
    }

    /**
     * Finds a substring given as a string.
     * @param needle Text to find.
     * @param from First position to search.
     * @return Zero-based position, or -1 when not found.
     */
    int indexOf(const String &needle, size_t from = 0) const
    {
        return indexOf(needle.c_str(), from);
    }

    /**
     * Finds the last occurrence of a character, like the real `String::lastIndexOf(char)`.
     * @param needle Character to find.
     * @return Zero-based position, or -1 when not found.
     */
    int lastIndexOf(char needle) const
    {
        size_t pos = value_.rfind(needle);
        return pos == std::string::npos ? -1 : static_cast<int>(pos);
    }

    /**
     * Returns the tail starting at @p start, like the real one-argument `String::substring()`.
     * @param start First character to keep.
     * @return The tail, or an empty string when @p start is at or past the end.
     */
    String substring(size_t start) const
    {
        if (start >= value_.size())
        {
            return String();
        }
        return String(value_.substr(start));
    }

    /**
     * Returns the characters in [@p start, @p end), clamped to the string length.
     *
     * Differs from the real `String::substring(left, right)`, which swaps reversed arguments; this shim
     * returns an empty string when @p end is not greater than @p start.
     * @param start First character to keep.
     * @param end One past the last character to keep.
     * @return The selected range, or an empty string.
     */
    String substring(size_t start, size_t end) const
    {
        if (start >= value_.size() || end <= start)
        {
            return String();
        }
        return String(value_.substr(start, end - start));
    }

    /**
     * Parses a leading decimal integer with `std::stol`, standing in for the real `atol()`-based `toInt()`.
     * @return Parsed value, or 0 when no digits are found or the value is out of range for `long`.
     */
    long toInt() const
    {
        try
        {
            size_t idx = 0;
            long value = std::stol(value_, &idx);
            return idx == 0 ? 0L : value;
        }
        catch (...)
        {
            return 0L;
        }
    }

    /**
     * Parses a leading floating-point number with `std::stof`, standing in for the real `atof()`-based
     * `toFloat()`.
     * @return Parsed value, or 0.0f when no number is found or the value is out of range for `float`.
     */
    float toFloat() const
    {
        try
        {
            size_t idx = 0;
            float value = std::stof(value_, &idx);
            return idx == 0 ? 0.0f : value;
        }
        catch (...)
        {
            return 0.0f;
        }
    }

    /**
     * Returns the NUL-terminated contents, like the real `String::c_str()`.
     * @return Pointer owned by this string, valid until it is modified or destroyed.
     */
    const char *c_str() const
    {
        return value_.c_str();
    }

    /**
     * Appends one byte, mirroring the `Print`-style write used by `StreamString`.
     * @param ch Byte to append.
     * @return Always 1.
     */
    size_t write(uint8_t ch)
    {
        value_.push_back(static_cast<char>(ch));
        return 1;
    }

    /**
     * Appends a byte buffer, mirroring the `Print`-style write used by `StreamString`.
     * @param data Bytes to append; must not be null when @p size is non-zero.
     * @param size Number of bytes to append.
     * @return @p size.
     */
    size_t write(const uint8_t *data, size_t size)
    {
        value_.append(reinterpret_cast<const char *>(data), size);
        return size;
    }

    /**
     * Compares two strings for equality.
     * @param lhs Left operand.
     * @param rhs Right operand.
     * @return True when both contain the same characters.
     */
    friend bool operator==(const String &lhs, const String &rhs)
    {
        return lhs.value_ == rhs.value_;
    }

    /**
     * Compares two strings for inequality.
     * @param lhs Left operand.
     * @param rhs Right operand.
     * @return True when the strings differ.
     */
    friend bool operator!=(const String &lhs, const String &rhs)
    {
        return !(lhs == rhs);
    }

    /**
     * Converts to `std::string`. Host-only convenience so tests can compare against standard strings.
     * @return Copy of the contents.
     */
    operator std::string() const
    {
        return value_;
    }

    /**
     * Concatenates a string and a C string.
     * @param lhs Leading text.
     * @param rhs Trailing NUL-terminated text; nullptr appends nothing.
     * @return New concatenated string.
     */
    friend String operator+(const String &lhs, const char *rhs)
    {
        String result(lhs);
        result += rhs;
        return result;
    }

    /**
     * Concatenates a C string and a string.
     * @param lhs Leading NUL-terminated text; nullptr is treated as empty.
     * @param rhs Trailing text.
     * @return New concatenated string.
     */
    friend String operator+(const char *lhs, const String &rhs)
    {
        String result(lhs);
        result += rhs;
        return result;
    }

    /**
     * Concatenates two strings.
     * @param lhs Leading text.
     * @param rhs Trailing text.
     * @return New concatenated string.
     */
    friend String operator+(const String &lhs, const String &rhs)
    {
        String result(lhs);
        result += rhs;
        return result;
    }

private:
    std::string value_;
};

/** Host stand-in for the Arduino `Print` base class: byte sink with text and integer formatting helpers. */
class Print
{
public:
    /** Destroys the sink. */
    virtual ~Print() = default;

    /**
     * Writes one byte, like the real pure virtual `Print::write(uint8_t)`.
     * @param ch Byte to write.
     * @return Number of bytes written (0 or 1).
     */
    virtual size_t write(uint8_t ch) = 0;

    /**
     * Writes a buffer byte by byte through write(uint8_t), like the real default implementation.
     * @param buffer Bytes to write; must not be null when @p size is non-zero.
     * @param size Number of bytes.
     * @return Total bytes reported written.
     */
    virtual size_t write(const uint8_t *buffer, size_t size)
    {
        size_t written = 0;
        for (size_t i = 0; i < size; ++i)
        {
            written += write(buffer[i]);
        }
        return written;
    }

    /**
     * Prints a C string without a line ending.
     * @param text NUL-terminated text; nullptr prints nothing.
     * @return Bytes written.
     */
    size_t print(const char *text)
    {
        if (!text)
        {
            return 0;
        }
        return write(reinterpret_cast<const uint8_t *>(text), std::strlen(text));
    }

    /**
     * Prints a string without a line ending.
     * @param text Text to print.
     * @return Bytes written.
     */
    size_t print(const String &text)
    {
        return print(text.c_str());
    }

    /**
     * Prints one character.
     * @param ch Character to print.
     * @return Bytes written.
     */
    size_t print(char ch)
    {
        return write(static_cast<uint8_t>(ch));
    }

    /**
     * Prints a signed integer in decimal. The real class also accepts a base argument.
     * @param value Number to print.
     * @return Bytes written.
     */
    size_t print(int value)
    {
        return print(std::to_string(value).c_str());
    }

    /**
     * Prints an unsigned integer in decimal.
     * @param value Number to print.
     * @return Bytes written.
     */
    size_t print(unsigned int value)
    {
        return print(std::to_string(value).c_str());
    }

    /**
     * Prints a signed long in decimal.
     * @param value Number to print.
     * @return Bytes written.
     */
    size_t print(long value)
    {
        return print(std::to_string(value).c_str());
    }

    /**
     * Prints an unsigned long in decimal.
     * @param value Number to print.
     * @return Bytes written.
     */
    size_t print(unsigned long value)
    {
        return print(std::to_string(value).c_str());
    }

    /**
     * Prints a line ending.
     *
     * Writes only "\n"; the real `Print::println()` writes "\r\n".
     * @return Bytes written.
     */
    size_t println()
    {
        return print("\n");
    }

    /**
     * Prints a C string followed by a line ending ("\n", see println()).
     * @param text NUL-terminated text; nullptr prints only the line ending.
     * @return Bytes written.
     */
    size_t println(const char *text)
    {
        size_t written = print(text);
        return written + println();
    }

    /**
     * Prints a string followed by a line ending ("\n", see println()).
     * @param text Text to print.
     * @return Bytes written.
     */
    size_t println(const String &text)
    {
        size_t written = print(text);
        return written + println();
    }
};

/** Host stand-in for the Arduino `Stream` interface: a `Print` sink that can also be read from. */
class Stream : public Print
{
public:
    /**
     * Reports buffered input.
     * @return Number of bytes that can be read without blocking.
     */
    virtual int available() = 0;

    /**
     * Reads one byte.
     * @return The byte, or -1 when no input is available.
     */
    virtual int read() = 0;

    /**
     * Returns the next byte without consuming it.
     * @return The byte, or -1 when no input is available.
     */
    virtual int peek() = 0;

    /** Waits until pending output is sent. */
    virtual void flush() = 0;
};

/**
 * Host stand-in for the Arduino-ESP32 `HardwareSerial` UART driver.
 *
 * Never yields input and captures every written byte in the public `output` string instead of sending it,
 * so tests can inspect the log output.
 */
class HardwareSerial : public Stream
{
public:
    /** Ignores the baud rate; the real call opens the UART. */
    void begin(unsigned long) {}
    /** Ignores the baud rate and frame configuration; the real call opens the UART. */
    void begin(unsigned long, uint32_t) {}
    /** Does nothing; the real call closes the UART. */
    void end() {}
    /**
     * Reports no input.
     * @return Always 0.
     */
    int available() override { return 0; }
    /**
     * Reads nothing.
     * @return Always -1.
     */
    int read() override { return -1; }
    /**
     * Peeks nothing.
     * @return Always -1.
     */
    int peek() override { return -1; }
    /** Does nothing; output is captured synchronously. */
    void flush() override {}
    /**
     * Appends a byte to `output`.
     * @param ch Byte to capture.
     * @return Always 1.
     */
    size_t write(uint8_t ch) override
    {
        output += static_cast<char>(ch);
        return 1;
    }
    using Print::write;
    /** Everything written to this port since construction or the last manual reset by a test. */
    std::string output;
};

/**
 * Controllable clock behind millis(). Tests set it with setMillis() or advanceMillis().
 *
 * `unsigned long` is 64-bit on LP64 hosts but 32-bit on the ESP32, so this counter does not wrap at
 * 2^32 like the real millis(). Wraparound tests must use 32-bit values in the code under test.
 */
inline unsigned long g_test_millis = 0;
/** Pin passed to the last rgbLedWrite() call. */
inline uint8_t g_neopixel_pin = 0;
/** Red channel passed to the last rgbLedWrite() call. */
inline uint8_t g_neopixel_r = 0;
/** Green channel passed to the last rgbLedWrite() call. */
inline uint8_t g_neopixel_g = 0;
/** Blue channel passed to the last rgbLedWrite() call. */
inline uint8_t g_neopixel_b = 0;

/**
 * Stands in for the Arduino `millis()` uptime clock.
 * @return The test-controlled value of g_test_millis; it only changes when a test changes it.
 */
inline unsigned long millis()
{
    return g_test_millis;
}

/**
 * Sets the test clock returned by millis(). Host-only helper.
 * @param value New uptime in milliseconds.
 */
inline void setMillis(unsigned long value)
{
    g_test_millis = value;
}

/**
 * Advances the test clock returned by millis(). Host-only helper.
 * @param delta Milliseconds to add.
 */
inline void advanceMillis(unsigned long delta)
{
    g_test_millis += delta;
}

/** Whether the SNTP client runs; configTime() starts it. Shared with the esp_sntp.h shim. */
inline bool g_test_sntp_enabled = false;
/** Number of configTime() calls. */
inline int g_test_config_time_calls = 0;
/** First server name passed to the last configTime() call; nullptr before the first call. */
inline const char *g_test_config_time_server = nullptr;

/**
 * Stands in for the Arduino-ESP32 `configTime()`, which (re)starts the SNTP client.
 *
 * Records the call and marks the client as running. Unlike the real call, it leaves the TZ
 * environment variable alone, so a test can tell whether the code under test changes TZ itself.
 * @param gmtOffset_sec Offset of the local time zone to UTC in seconds.
 * @param daylightOffset_sec Daylight saving offset in seconds.
 * @param server1 First NTP server name.
 * @param server2 Second NTP server name, may be nullptr.
 * @param server3 Third NTP server name, may be nullptr.
 */
inline void configTime(long gmtOffset_sec, int daylightOffset_sec, const char *server1, const char *server2 = nullptr,
                       const char *server3 = nullptr)
{
    (void)gmtOffset_sec;
    (void)daylightOffset_sec;
    (void)server2;
    (void)server3;
    ++g_test_config_time_calls;
    g_test_config_time_server = server1;
    g_test_sntp_enabled = true;
}

/**
 * Stands in for the Arduino `delay()`.
 *
 * Returns immediately and does not advance millis(), unlike the real call, so a loop that waits for
 * millis() to move while calling delay() never terminates on the host.
 */
inline void delay(unsigned long)
{
}

/** Stands in for the Arduino `yield()`; does nothing because the host tests run single-threaded. */
inline void yield()
{
}

/**
 * Stands in for the Arduino-ESP32 `rgbLedWrite()` (RGB LED driver).
 *
 * Records the arguments in the g_neopixel_* globals instead of driving the LED.
 * @param pin GPIO number of the LED.
 * @param r Red brightness 0-255.
 * @param g Green brightness 0-255.
 * @param b Blue brightness 0-255.
 */
inline void rgbLedWrite(uint8_t pin, uint8_t r, uint8_t g, uint8_t b)
{
    g_neopixel_pin = pin;
    g_neopixel_r = r;
    g_neopixel_g = g;
    g_neopixel_b = b;
}
