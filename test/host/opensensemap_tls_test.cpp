// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <iostream>
#include <vector>

#include "OpenSenseMap/OpenSenseMapTls.h"

namespace
{
/** Fake TLS client that replays scripted available() and connected() results, repeating the last one. */
struct FakeClient
{
    std::vector<int> availableSequence;
    std::vector<bool> connectedSequence;
    size_t availableIndex = 0;
    size_t connectedIndex = 0;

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
     * @return Next value of connectedSequence, its last value once exhausted, or true when it is empty.
     */
    bool connected()
    {
        if (connectedIndex < connectedSequence.size())
        {
            return connectedSequence[connectedIndex++];
        }
        return connectedSequence.empty() ? true : connectedSequence.back();
    }
};

/** Positive return values (byte counts) normalize to 0; negative mbedTLS codes pass through. */
void testPositiveCodesAreNotTreatedAsTlsErrors()
{
    assert(OpenSenseMapTls::normalizeMbedTlsErrorCode(56) == 0);
    assert(OpenSenseMapTls::normalizeMbedTlsErrorCode(-56) == -56);
}

/** Only -0x0038 (MBEDTLS_ERR_CTR_DRBG_INPUT_TOO_BIG) counts as the CTR-DRBG input error. */
void testCtrDrbgDetectionOnlyMatchesRealMbedTlsError()
{
    assert(OpenSenseMapTls::isCtrDrbgInputTooLarge(-0x0038));
    assert(!OpenSenseMapTls::isCtrDrbgInputTooLarge(56));
    assert(!OpenSenseMapTls::isCtrDrbgInputTooLarge(0));
}

/** waitForResponse() succeeds as soon as data becomes available within the timeout. */
void testWaitForResponseReturnsTrueWhenDataArrives()
{
    FakeClient client{{0, 0, 12}, {true, true, true}};
    unsigned long now = 0;
    const bool ok = OpenSenseMapTls::waitForResponse(
        client,
        100,
        [&now]() { return now; },
        [&now]() { now += 10; });
    assert(ok);
}

/** waitForResponse() keeps polling while connected() reports false and succeeds when data arrives. */
void testWaitForResponseIgnoresEarlyDisconnectStateWhilePolling()
{
    FakeClient client{{0, 0, 8}, {false, false, false}};
    unsigned long now = 0;
    const bool ok = OpenSenseMapTls::waitForResponse(
        client,
        100,
        [&now]() { return now; },
        [&now]() { now += 10; });
    assert(ok);
}

/** waitForResponse() fails when no data arrives before the timeout. */
void testWaitForResponseReturnsFalseOnTimeout()
{
    FakeClient client{{0, 0, 0, 0}, {true, true, true, true}};
    unsigned long now = 0;
    const bool ok = OpenSenseMapTls::waitForResponse(
        client,
        25,
        [&now]() { return now; },
        [&now]() { now += 10; });
    assert(!ok);
}

/** waitForResponse() fails immediately when available() reports an error. */
void testWaitForResponseStopsOnReadError()
{
    FakeClient client{{-1}, {true}};
    unsigned long now = 0;
    const bool ok = OpenSenseMapTls::waitForResponse(
        client,
        100,
        [&now]() { return now; },
        [&now]() { now += 10; });
    assert(!ok);
}
} // namespace

/**
 * Runs the openSenseMap TLS tests.
 * @return 0 when every test passes; a failed assertion aborts the process.
 */
int main()
{
    testPositiveCodesAreNotTreatedAsTlsErrors();
    testCtrDrbgDetectionOnlyMatchesRealMbedTlsError();
    testWaitForResponseReturnsTrueWhenDataArrives();
    testWaitForResponseIgnoresEarlyDisconnectStateWhilePolling();
    testWaitForResponseReturnsFalseOnTimeout();
    testWaitForResponseStopsOnReadError();
    std::cout << "opensensemap tls tests passed\n";
    return 0;
}
