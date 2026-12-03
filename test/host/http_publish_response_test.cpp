// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <vector>

#include "Publishing/HttpPublishResponse.h"

namespace
{
/** Fake HTTP client that replays scripted available() and connected() results and serves a fixed payload. */
struct FakeClient
{
    std::vector<int> availableSequence;
    std::vector<bool> connectedSequence;
    std::string payload;
    size_t availableIndex = 0;
    size_t connectedIndex = 0;
    size_t readIndex = 0;

    /**
     * Returns the next scripted byte count.
     * @return Next value of availableSequence, its last value once exhausted, or 0 when it is empty.
     */
    int available()
    {
        if (availableIndex < availableSequence.size())
        {
            return availableSequence[availableIndex++];
        }
        return availableSequence.empty() ? 0 : availableSequence.back();
    }

    /**
     * Returns the next scripted connection state.
     * @return Next value of connectedSequence, its last value once exhausted, or false when it is empty.
     */
    bool connected()
    {
        if (connectedIndex < connectedSequence.size())
        {
            return connectedSequence[connectedIndex++];
        }
        return connectedSequence.empty() ? false : connectedSequence.back();
    }

    /**
     * Reads the next payload byte.
     * @return The byte as 0-255, or -1 when the payload is exhausted.
     */
    int read()
    {
        if (readIndex >= payload.size())
        {
            return -1;
        }
        return static_cast<unsigned char>(payload[readIndex++]);
    }
};

/** An HTTP/1.0 200 status line that becomes readable after a delay counts as success and is kept as status line and trace. */
void testAcceptsHttp10StatusAfterDelayedReadableBytes()
{
    FakeClient client{
        {0, 0, 17, 16, 15, 14, 13, 12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1, 0},
        {true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, false},
        "HTTP/1.0 200 OK\r\nHeader: x\r\n\r\n"};

    unsigned long now = 0;
    const auto result = HttpPublishResponse::readStatus(
        client,
        100,
        [&now]() { return now; },
        [&now]() { now += 10; });

    assert(result.success);
    assert(result.failure == HttpPublishResponse::FailureKind::None);
    assert(result.statusCode == 200);
    assert(std::string(result.statusLine.c_str()) == "HTTP/1.0 200 OK");
    assert(std::string(result.trace.c_str()) == "HTTP/1.0 200 OK");
}

/** A reply that is not an HTTP status line fails as InvalidStatusLine and keeps the raw line as trace. */
void testMalformedStatusCapturesTrace()
{
    FakeClient client{{5, 4, 3, 2, 1, 0}, {true, true, true, true, true, false}, "OK\r\n"};
    unsigned long now = 0;

    const auto result = HttpPublishResponse::readStatus(
        client,
        100,
        [&now]() { return now; },
        [&now]() { now += 10; });

    assert(!result.success);
    assert(result.failure == HttpPublishResponse::FailureKind::InvalidStatusLine);
    assert(result.statusCode == 0);
    assert(std::string(result.statusLine.c_str()) == "OK");
    assert(std::string(result.trace.c_str()) == "OK");
}

/** A server that disconnects without sending anything fails as NoResponse with an empty trace. */
void testNoResponseBeforeDisconnectIsReported()
{
    FakeClient client{{0, 0, 0}, {true, false, false}, ""};
    unsigned long now = 0;

    const auto result = HttpPublishResponse::readStatus(
        client,
        25,
        [&now]() { return now; },
        [&now]() { now += 10; });

    assert(!result.success);
    assert(result.failure == HttpPublishResponse::FailureKind::NoResponse);
    assert(result.statusCode == 0);
    assert(std::string(result.statusLine.c_str()).empty());
    assert(std::string(result.trace.c_str()).empty());
}
} // namespace

/**
 * Runs the HTTP publish response tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testAcceptsHttp10StatusAfterDelayedReadableBytes();
    testMalformedStatusCapturesTrace();
    testNoResponseBeforeDisconnectIsReported();
    std::cout << "http publish response tests passed\n";
    return 0;
}
