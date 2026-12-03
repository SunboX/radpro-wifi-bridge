/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <cstdlib>
#include <cstring>

namespace HttpPublishResponse
{
enum class FailureKind
{
    None,
    NoResponse,
    InvalidStatusLine,
    HttpError,
    ReadError,
};

struct Result
{
    bool success = false;
    int statusCode = 0;
    String statusLine;
    String trace;
    FailureKind failure = FailureKind::None;
};

/**
 * Returns a short, stable English label for a failure kind.
 *
 * Publishers use the label in serial logs and as the `lastError` text of
 * `PublisherHealth`, so the strings are part of the diagnostics output.
 *
 * @param failure Failure kind to describe.
 * @return Static, NUL-terminated label (never null); "unknown" for values
 *         outside the enum.
 */
inline const char *failureText(FailureKind failure)
{
    switch (failure)
    {
    case FailureKind::None:
        return "none";
    case FailureKind::NoResponse:
        return "no response";
    case FailureKind::InvalidStatusLine:
        return "invalid status line";
    case FailureKind::HttpError:
        return "http error";
    case FailureKind::ReadError:
        return "read error";
    }
    return "unknown";
}

/**
 * Checks whether a line looks like an HTTP response status line.
 *
 * Only the `HTTP/` prefix of the RFC 9112 status line is checked; the
 * version and status code are not validated here.
 *
 * @param line Line without the trailing CR/LF.
 * @return true if the line starts with "HTTP/".
 */
inline bool isHttpStatusLine(const String &line)
{
    return line.startsWith("HTTP/");
}

/**
 * Extracts the numeric status code from an HTTP status line.
 *
 * Parses the digits after the first space (`HTTP/1.1 204 No Content` -> 204)
 * with `atoi`, so trailing text is ignored.
 *
 * @param line Status line without the trailing CR/LF.
 * @return Parsed status code, or 0 if the line has no space or no leading
 *         digits after it.
 */
inline int parseStatusCode(const String &line)
{
    const char *raw = line.c_str();
    if (!raw)
    {
        return 0;
    }

    const char *space = std::strchr(raw, ' ');
    if (!space)
    {
        return 0;
    }

    return std::atoi(space + 1);
}

/**
 * Busy-waits until the client has at least one byte to read.
 *
 * Blocks the calling task for at most `timeoutMs`. Elapsed time is computed
 * as `nowFn() - startedAt`, which stays correct across `millis()` wraparound.
 * `yieldFn` runs between polls and must service the watchdog and other
 * cooperative work (publishers pass `CooperativePump::service()`).
 *
 * @param client Connected client exposing `int available()`.
 * @param timeoutMs Maximum wait in milliseconds.
 * @param nowFn Callable returning the current time in milliseconds.
 * @param yieldFn Callable invoked once per idle poll.
 * @return FailureKind::None when data is available, ReadError if
 *         `available()` reports a negative value, NoResponse on timeout.
 */
template <typename Client, typename NowFn, typename YieldFn>
FailureKind waitForReadable(Client &client,
                            unsigned long timeoutMs,
                            NowFn nowFn,
                            YieldFn yieldFn)
{
    const unsigned long startedAt = nowFn();
    while ((nowFn() - startedAt) < timeoutMs)
    {
        const int available = client.available();
        if (available < 0)
        {
            return FailureKind::ReadError;
        }
        if (available > 0)
        {
            return FailureKind::None;
        }

        yieldFn();
    }

    return FailureKind::NoResponse;
}

/**
 * Reads one line from the bytes the client already has buffered.
 *
 * Does not wait: it stops at LF, at a read error, or when no more bytes are
 * available, so a line split across TCP/TLS fragments is returned partially.
 * CR characters are dropped. The returned line itself is not length-limited;
 * only the copy appended to `trace` is capped.
 *
 * @param client Client exposing `available()` and `read()`.
 * @param maxTraceBytes Stop appending to `trace` once it holds this many
 *        bytes.
 * @param trace Diagnostic copy of the received bytes; appended to in place.
 * @return Received line without CR/LF (possibly empty).
 */
template <typename Client>
String readLine(Client &client, size_t maxTraceBytes, String &trace)
{
    String line;
    while (client.available() > 0)
    {
        const int ch = client.read();
        if (ch < 0)
        {
            break;
        }

        if (ch == '\n')
        {
            break;
        }
        if (ch == '\r')
        {
            continue;
        }

        const char c = static_cast<char>(ch);
        const char text[2] = {c, '\0'};
        line += text;
        if (trace.length() < maxTraceBytes)
        {
            trace += text;
        }
    }

    return line;
}

/**
 * Waits for and classifies the HTTP status line of a response (blocking).
 *
 * Blocks for at most `timeoutMs` until the first byte arrives (see
 * waitForReadable()), then reads the status line from the bytes already
 * buffered. Any 2xx status counts as success. Used by the GMCMap, Radmon,
 * OpenRadiation and Safecast publishers and the OpenRadiation lookup page on
 * the main loop task; the response body is left unread in the client.
 *
 * @param client Connected client after the request was written.
 * @param timeoutMs Maximum wait for the first response byte, in milliseconds.
 * @param nowFn Callable returning the current time in milliseconds.
 * @param yieldFn Callable invoked while waiting (watchdog/cooperative work).
 * @param maxTraceBytes Cap for Result::trace, in bytes (default 160).
 * @return Result with success, parsed status code, trimmed status line,
 *         trace, and the failure kind (None on success).
 */
template <typename Client, typename NowFn, typename YieldFn>
Result readStatus(Client &client,
                  unsigned long timeoutMs,
                  NowFn nowFn,
                  YieldFn yieldFn,
                  size_t maxTraceBytes = 160)
{
    Result result;
    result.failure = waitForReadable(client, timeoutMs, nowFn, yieldFn);
    if (result.failure != FailureKind::None)
    {
        return result;
    }

    result.statusLine = readLine(client, maxTraceBytes, result.trace);
    result.statusLine.trim();
    result.trace.trim();

    if (!isHttpStatusLine(result.statusLine))
    {
        result.failure = FailureKind::InvalidStatusLine;
        return result;
    }

    result.statusCode = parseStatusCode(result.statusLine);
    if (result.statusCode >= 200 && result.statusCode < 300)
    {
        result.success = true;
        result.failure = FailureKind::None;
        return result;
    }

    result.failure = FailureKind::HttpError;
    return result;
}
} // namespace HttpPublishResponse
