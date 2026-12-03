/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

namespace OpenSenseMapBackoff
{
// Leave headroom below the API limit, including other clients on the same IP.
constexpr unsigned long kMinPublishGapMs = 15000;

/**
 * Computes the retry delay after a failed OpenSenseMap upload.
 *
 * Exponential back-off starting at 10 s and doubling per consecutive failure
 * up to 60 s. HTTP 429 (Too Many Requests) always waits the full 60 s, as
 * documented in docs/opensensemap.md. The caller adds random jitter.
 *
 * @param failures Consecutive failures including the current one; 0 and 1
 *        both yield the base delay.
 * @param httpStatusCode Status code of the failed attempt, or 0 if none.
 * @return Delay in milliseconds, 10000-60000.
 */
inline unsigned long retryDelayMs(unsigned failures, int httpStatusCode)
{
    constexpr unsigned long kMaxBackoffMs = 60000;
    if (httpStatusCode == 429)
    {
        return kMaxBackoffMs;
    }

    unsigned long backoff = 10000;
    for (unsigned i = 1; i < failures && backoff < kMaxBackoffMs; ++i)
    {
        backoff *= 2;
        if (backoff > kMaxBackoffMs)
        {
            backoff = kMaxBackoffMs;
        }
    }
    return backoff;
}

/**
 * Keeps a retry suppression that is still running when new data arrives.
 *
 * New readings must not cancel an active back-off (for example after HTTP
 * 429). The signed difference keeps the comparison correct across `millis()`
 * wraparound as long as the deadline is less than about 24.8 days away.
 *
 * @param now Current time in milliseconds (`millis()`).
 * @param suppressUntilMs Absolute `millis()` deadline of the back-off, or 0
 *        if none is active.
 * @return `suppressUntilMs` while it lies in the future, otherwise 0.
 */
inline unsigned long preserveActiveSuppression(unsigned long now, unsigned long suppressUntilMs)
{
    if (suppressUntilMs != 0 && static_cast<long>(now - suppressUntilMs) < 0)
    {
        return suppressUntilMs;
    }
    return 0;
}
} // namespace OpenSenseMapBackoff
