// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <cstdint>
#include <string>
#include "Http/HttpHeaderReader.h"

/** Fake socket client that releases one byte every `interval` ms of the shared fake clock. */
struct Client
{
    std::string data;
    uint32_t &now;
    uint32_t interval = 0;
    size_t pos = 0;

    /**
     * Reads the next byte once the fake clock has reached `pos * interval`.
     * @return The byte as 0-255, or -1 when all data was read or the next byte is not due yet.
     */
    int read()
    {
        if (pos == data.size() || now < pos * interval)
        {
            return -1;
        }
        return static_cast<unsigned char>(data[pos++]);
    }
};

/**
 * Verifies RadProHttp::HeaderReader: complete CRLF lines are returned without consuming the body, a slow
 * client times out after exactly kTimeoutMs, the deadline spans all lines of one request instead of
 * restarting per line, input beyond kMaxBytes is rejected, bare LF/CR and unterminated lines fail, and
 * the timeout works across a 32-bit clock wraparound.
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    using RadProHttp::HeaderReader;
    uint32_t now = 0;
    unsigned waits = 0;
    /**
     * Fake clock.
     * @return Current fake time in milliseconds.
     */
    auto clock = [&]() { return now; };
    /** Fake idle wait that advances the clock by 1 ms and counts the call. */
    auto idle = [&]() { ++now; ++waits; };
    std::string line;
    Client normal{"POST /backup/restore HTTP/1.1\r\nContent-Length: 4\r\n\r\nBODY", now};
    HeaderReader reader(now);
    assert(reader.readLine(normal, line, clock, idle) && line == "POST /backup/restore HTTP/1.1");
    assert(reader.readLine(normal, line, clock, idle) && line == "Content-Length: 4");
    assert(reader.readLine(normal, line, clock, idle) && line.empty());
    assert(normal.data.substr(normal.pos) == "BODY"); // Deadline/budget never consume the upload body.

    now = 0;
    waits = 0;
    Client slow{"X-Slow: aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\r\n", now, 350};
    HeaderReader slowReader(now);
    assert(!slowReader.readLine(slow, line, clock, idle));
    assert(now == HeaderReader::kTimeoutMs && waits > 0 && slow.pos < slow.data.size());

    now = 0;
    Client split{"one\r\ntwo\r\n", now, 350};
    HeaderReader shared(now);
    assert(shared.readLine(split, line, clock, idle));
    assert(!shared.readLine(split, line, clock, idle)); // The deadline isn't reset per line/byte.

    now = 0;
    Client huge{std::string(HeaderReader::kMaxBytes + 20, 'a'), now};
    HeaderReader bounded(now);
    assert(!bounded.readLine(huge, line, clock, idle));
    assert(huge.pos == HeaderReader::kMaxBytes && now > 0);
    for (auto text : {"bad\n", "bad\rX", "bad\r", "unfinished"})
    {
        now = 0;
        Client incomplete{text, now};
        HeaderReader malformed(now);
        assert(!malformed.readLine(incomplete, line, clock, idle));
    }
    now = UINT32_MAX - 100;
    Client silent{"", now};
    HeaderReader wrapping(now);
    assert(!wrapping.readLine(silent, line, clock, idle));
    assert(now == static_cast<uint32_t>(UINT32_MAX - 100 + HeaderReader::kTimeoutMs));
}
