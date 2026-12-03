// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <stddef.h>
#include <stdint.h>

namespace RadProHttp
{
// One budget for the request line and all headers. The body has its own reader.
class HeaderReader
{
public:
    static constexpr uint32_t kTimeoutMs = 3000;
    static constexpr size_t kMaxBytes = 8192;

    /**
     * Starts the budget for one request.
     *
     * @param started millis() when the request started.
     */
    explicit HeaderReader(uint32_t started) : started_(started) {}

    /**
     * Reads one CRLF-terminated line of the request head.
     *
     * Compiled into the patched Arduino WebServer parser (see
     * cmake/arduino_http_headers.cmake), so it runs in the HTTP handler on the
     * loop task. Polls the client until a line is complete, kTimeoutMs has
     * passed since construction, or kMaxBytes have been read across all lines.
     *
     * @tparam Client Type with `int read()` returning a byte or a negative value
     *         when none is available.
     * @tparam Line String type with `operator=(const char *)`, `operator+=(char)`
     *         and `length()`.
     * @param client Connection to read from.
     * @param line Receives the line without CRLF. Cleared first.
     * @param clock Callable returning a 32-bit millisecond clock.
     * @param idle Callable that blocks for at least one tick; called while no
     *         byte is available and after every 128 bytes.
     * @return true for a line ended by CRLF, false on timeout, budget
     *         exhaustion, a bare LF, a NUL byte, CR without LF, or a failed
     *         String append (out of memory).
     */
    template <typename Client, typename Line, typename Clock, typename Idle>
    bool readLine(Client &client, Line &line, Clock clock, Idle idle)
    {
        line = "";
        bool carriageReturn = false;
        for (;;)
        {
            if (static_cast<uint32_t>(clock() - started_) >= kTimeoutMs || bytes_ >= kMaxBytes)
            {
                return false;
            }
            const int value = client.read();
            if (value < 0)
            {
                idle(); // Block for a tick so the CPU's idle task can feed its watchdog.
                continue;
            }
            ++bytes_;
            // HTTP/1.1 (RFC 9112) ends header lines with CRLF; a bare LF or NUL is rejected.
            if (carriageReturn)
            {
                return value == '\n';
            }
            if (value == '\r')
            {
                carriageReturn = true;
            }
            else if (value == '\n' || value == 0)
            {
                return false;
            }
            else
            {
                const size_t previous = line.length();
                line += static_cast<char>(value);
                if (line.length() != previous + 1)
                {
                    return false;
                }
            }
            if (bytes_ % 128 == 0)
            {
                idle();
            }
        }
    }

private:
    uint32_t started_;
    size_t bytes_ = 0;
};
}
