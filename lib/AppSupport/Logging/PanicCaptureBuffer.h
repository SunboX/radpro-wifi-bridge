/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <stddef.h>
#include <stdint.h>

/**
 * Fixed-size text buffer for panic output that survives a reset in RTC memory.
 *
 * The length is stored with its bitwise inverse and the text with an FNV-1a
 * hash, so uninitialized or partly written memory is rejected after boot.
 */
namespace PanicCaptureBuffer
{
constexpr uint32_t kMagic = 0x50414e31;
constexpr size_t kCapacity = 3072;

/** Buffer layout. Also stored byte-for-byte in NVS, so keep it stable. */
struct State
{
    uint32_t magic, length, lengthInverse, hash, truncated, bootId;
    char elfSha256[65];
    char text[kCapacity];
};

/**
 * Empties the buffer and marks it valid.
 *
 * The magic is cleared first and set last, so an interrupted reset leaves the
 * buffer invalid.
 *
 * @param state Buffer to reset.
 */
inline void reset(volatile State &state)
{
    state.magic = 0;
    state.length = 0;
    state.lengthInverse = ~uint32_t(0);
    state.hash = 2166136261u; // FNV-1a 32-bit offset basis.
    state.truncated = 0;
    state.bootId = 0;
    state.elfSha256[0] = 0;
    state.text[0] = 0;
    state.magic = kMagic;
}

/**
 * Checks the magic and the length fields without hashing the text.
 *
 * @param state Buffer to check.
 * @return true when the header is consistent.
 */
inline bool headerValid(const volatile State &state)
{
    return state.magic == kMagic && state.length <= kCapacity - 1 &&
           state.lengthInverse == ~state.length;
}

// Forced inline so append() runs as part of the IRAM caller rather than from flash.
#if defined(ESP_PLATFORM)
#define PANIC_ALWAYS_INLINE __attribute__((always_inline)) inline
#else
#define PANIC_ALWAYS_INLINE inline
#endif

/**
 * Appends one character and keeps the text NUL-terminated.
 *
 * Runs inside the panic handler: no heap, locks or calls. Sets the truncated
 * flag once kCapacity - 1 characters are stored and drops further input.
 * Ignores a buffer that was never reset.
 *
 * @param state Buffer to append to.
 * @param c Character to append.
 */
PANIC_ALWAYS_INLINE void append(volatile State &state, char c)
{
    // Panic printing is serialized by IDF after the other core is stalled.
    if (state.magic != kMagic || state.length >= kCapacity)
    {
        return;
    }
    const uint32_t length = state.length;
    if (length == kCapacity - 1)
    {
        state.truncated = 1;
        return;
    }
    state.text[length] = c;
    state.text[length + 1] = 0;
    state.hash = (state.hash ^ static_cast<unsigned char>(c)) * 16777619u; // FNV-1a prime.
    state.lengthInverse = ~(length + 1);
    state.length = length + 1;
}

/**
 * Checks the header, the hash and the terminator of the text.
 *
 * @param state Buffer to check.
 * @return true when the buffer holds a complete, uncorrupted capture.
 */
inline bool valid(const volatile State &state)
{
    if (!headerValid(state))
    {
        return false;
    }
    uint32_t hash = 2166136261u;
    for (uint32_t n = 0; n < state.length; ++n)
    {
        hash = (hash ^ static_cast<unsigned char>(state.text[n])) * 16777619u;
    }
    return hash == state.hash && state.text[state.length] == 0;
}
#undef PANIC_ALWAYS_INLINE
}
