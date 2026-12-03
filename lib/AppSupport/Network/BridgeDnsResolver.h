// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <cstdint>

/**
 * Bounded, thread-safe host name resolution for Arduino's WiFiGenericClass.
 *
 * A worker task resolves one name at a time through lwip_getaddrinfo(), which
 * runs DNS on tcpip_thread and owns its callback storage. Callers wait at most
 * 15000 ms. The build patches WiFiGenericClass::hostByName() to call
 * radpro_resolve_hostname() (see cmake/arduino_dns.cmake).
 */
namespace BridgeDnsResolver
{
/** Resolver state and lifetime counters for diagnostics. */
struct Snapshot
{
    bool ready;               ///< begin() succeeded.
    bool pending;             ///< A request is queued, running or abandoned but unfinished.
    uint32_t lookups;         ///< Lookups started, including ones that could not be queued.
    uint32_t successes;       ///< Lookups that returned an IPv4 address.
    uint32_t failures;        ///< Lookups that failed or could not be queued.
    uint32_t timeouts;        ///< Lookups abandoned after the caller deadline.
    uint32_t busy;            ///< Calls rejected because an abandoned lookup still ran or the name was invalid.
    uint32_t lateCompletions; ///< Worker results that arrived after their caller gave up.
};

/**
 * Starts the resolver worker task (`bridge-dns`, 4096-byte stack, priority 1).
 *
 * Call once from setup(). The calling task becomes the service task.
 * The optional callback runs only on the setup task, while it awaits DNS.
 * It must not start another lookup or call into the web portal.
 *
 * @param serviceWhileWaiting Function called about every 10 ms while the
 *        service task waits for DNS, or null.
 * @return true when ready (also when already started), false when the queue,
 *         mutex or task could not be created.
 */
bool begin(void (*serviceWhileWaiting)() = nullptr);

/**
 * Returns the current state and counters. Lock-free; callable from any task.
 *
 * @return Snapshot of atomics read one by one, so counters may be mutually
 *         inconsistent by one lookup.
 */
Snapshot snapshot();
}

/**
 * Resolves a host name to an IPv4 address with a bounded wait.
 *
 * Called by the patched WiFiGenericClass::hostByName() from any task. Callers
 * are serialized; one waits up to 15000 ms for another caller, then up to
 * 15000 ms for its own lookup. On the service task the begin() callback runs
 * during the wait; other tasks sleep in 10 ms steps.
 *
 * @param hostname NUL-terminated name, shorter than 256 bytes. Null or empty fails.
 * @param address Receives the address in network byte order, 0 on failure.
 *        Null fails.
 * @return 1 on success, 0 on failure, timeout or when the resolver is not ready.
 */
extern "C" int radpro_resolve_hostname(const char *hostname, uint32_t *address);
