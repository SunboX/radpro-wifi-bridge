// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace RadProUpdate
{
/**
 * Bounded text record of the bytes exchanged with the detector's system
 * bootloader, for error messages that show where the AN3155 handshake broke
 * without a serial console or a logic analyzer.
 *
 * Format: every write is ">" and every read "<" followed by the bytes in
 * lower-case hex, entries separated by a space, for example
 * ">7f <79 >02fd <1f". A read that ended early adds "<timeout" after the bytes
 * that did arrive. Once the text would exceed kCapacity - 1 characters, "..."
 * marks the cut and later entries are dropped, so long transfers (256-byte
 * flash blocks) cost no memory beyond the fixed buffer.
 *
 * Not synchronized: owned and used by one task (the update worker).
 */
class SerialTrace
{
public:
    /** Buffer size in bytes including the terminating NUL. */
    static constexpr size_t kCapacity = 160;

    /** Starts with an empty trace. */
    SerialTrace() { clear(); }

    /** Discards all entries. */
    void clear()
    {
        text_[0] = '\0';
        length_ = 0;
        full_ = false;
    }

    /**
     * Records bytes sent to the bootloader.
     *
     * @param data Bytes; may be null only when @p size is 0.
     * @param size Number of bytes; 0 records an empty entry.
     */
    void sent(const uint8_t *data, size_t size) { entry('>', data, size); }

    /**
     * Records bytes received from the bootloader.
     *
     * @param data Bytes; may be null only when @p size is 0.
     * @param size Number of bytes; 0 records an empty entry.
     */
    void received(const uint8_t *data, size_t size) { entry('<', data, size); }

    /** Records that a read ended before all requested bytes arrived. */
    void timeout() { append(length_ ? " <timeout" : "<timeout"); }

    /**
     * @return NUL-terminated trace; empty when nothing was recorded. Valid until
     *         the next call that changes the trace.
     */
    const char *text() const { return text_; }

private:
    /**
     * Appends one direction marker and the hex bytes, with a leading space
     * unless the trace is empty.
     *
     * @param direction '>' for sent, '<' for received.
     * @param data      Bytes; may be null only when @p size is 0.
     * @param size      Number of bytes.
     */
    void entry(char direction, const uint8_t *data, size_t size)
    {
        char head[3] = {' ', direction, '\0'};
        append(length_ ? head : head + 1);
        for (size_t i = 0; i < size && !full_; ++i)
        {
            char hex[3];
            snprintf(hex, sizeof(hex), "%02x", data[i]);
            append(hex);
        }
    }

    /**
     * Appends text, or "..." once and nothing afterwards when it does not fit.
     *
     * @param text NUL-terminated text; must not be null.
     */
    void append(const char *text)
    {
        size_t needed = 0;
        while (text[needed])
        {
            ++needed;
        }
        // Keep room for the "..." marker so the cut is always visible.
        if (full_ || length_ + needed > kCapacity - 4)
        {
            if (!full_)
            {
                snprintf(text_ + length_, kCapacity - length_, "...");
                length_ += 3;
                full_ = true;
            }
            return;
        }
        for (size_t i = 0; i < needed; ++i)
        {
            text_[length_++] = text[i];
        }
        text_[length_] = '\0';
    }

    char text_[kCapacity];
    size_t length_ = 0;
    bool full_ = false;
};
}
