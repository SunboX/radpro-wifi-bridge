// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include "Network/ClientTimeout.h"

/** Stand-in for the Arduino `Stream` base; its setTimeout() is not virtual in the framework either. */
struct Stream
{
    unsigned long streamTimeoutMs = 1000;

    /**
     * Sets the timeout of the buffered stream readers.
     * @param timeoutMs Timeout in milliseconds.
     */
    void setTimeout(unsigned long timeoutMs)
    {
        streamTimeoutMs = timeoutMs;
    }
};

/** Stand-in for Arduino-ESP32 3.x `NetworkClient`, which keeps its socket timeout separately. */
struct Client : Stream
{
    int socketTimeoutMs = 3000;

    /**
     * Sets the timeout of the TCP connect and of each socket send and receive.
     * @param milliseconds Timeout in milliseconds.
     */
    void setConnectionTimeout(uint32_t milliseconds)
    {
        socketTimeoutMs = static_cast<int>(milliseconds);
    }
};

/**
 * Verifies that ClientTimeout::apply() sets the socket and the stream timeout, both in milliseconds.
 * @return 0 when every assertion passes; a failed assertion aborts the process.
 */
int main()
{
    Client client;
    ClientTimeout::apply(client, 15000);
    assert(client.socketTimeoutMs == 15000);
    assert(client.streamTimeoutMs == 15000);
    ClientTimeout::apply(client, 1); // Shorter values replace longer ones.
    assert(client.socketTimeoutMs == 1 && client.streamTimeoutMs == 1);
    return 0;
}
