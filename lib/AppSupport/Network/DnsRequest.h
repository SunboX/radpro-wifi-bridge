// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>

namespace BridgeDns
{
// One bounded request, owned by the resolver rather than the caller's stack.
// An abandoned request cannot be reused until its worker has finished.
// The caller side (start, complete, take, abandon) runs under the resolver's
// caller mutex; the worker side (workerStart, name, workerFinish) runs on the
// worker task. The atomic state hands the name and result over between them.
class Request
{
public:
    /** Lifecycle: Idle -> Queued -> Running -> Complete -> Idle, or Abandoned until the worker lets go. */
    enum class State { Idle, Queued, Running, Complete, Abandoned };

    /**
     * Claims the request for a new name. Caller side.
     *
     * @param name NUL-terminated host name, copied. Must be non-empty and
     *        shorter than 256 bytes.
     * @return true when queued, false when the request is busy or the name is
     *         null, empty or too long.
     */
    bool start(const char *name)
    {
        if (state_.load() != State::Idle || !name || !name[0] || std::strlen(name) >= sizeof(name_))
        {
            return false;
        }
        std::strcpy(name_, name);
        state_.store(State::Queued);
        return true;
    }

    /**
     * Takes a queued request for resolution. Worker side; also used by the
     * caller to release a request it abandoned before queueing it.
     *
     * @return true when the request is now Running, false when it was not
     *         queued. An abandoned request is released to Idle.
     */
    bool workerStart()
    {
        State expected = State::Queued;
        if (state_.compare_exchange_strong(expected, State::Running))
        {
            return true;
        }
        if (expected == State::Abandoned)
        {
            state_.store(State::Idle);
        }
        return false;
    }

    /**
     * Returns the name to resolve. Worker side, while Running.
     *
     * @return NUL-terminated name owned by the request.
     */
    const char *name() const { return name_; }

    /**
     * Stores the result. Worker side.
     *
     * @param success Whether an IPv4 address was found.
     * @param address IPv4 address in network byte order.
     * @return true when the caller still waits, false when it gave up; the
     *         request is then released to Idle.
     */
    bool workerFinish(bool success, uint32_t address)
    {
        success_ = success;
        address_ = address;
        State expected = State::Running;
        if (state_.compare_exchange_strong(expected, State::Complete))
        {
            return true;
        }
        // Only the worker releases a request that outlived its caller.
        state_.store(State::Idle);
        return false;
    }

    /**
     * Reports whether the worker stored a result.
     *
     * @return true when Complete.
     */
    bool complete() const { return state_.load() == State::Complete; }

    /**
     * Reports whether the request can be started.
     *
     * @return true when Idle.
     */
    bool idle() const { return state_.load() == State::Idle; }

    /**
     * Takes a completed result and releases the request. Caller side, only
     * after complete() returned true.
     *
     * @param address Receives the address in network byte order, 0 on failure.
     * @return Whether the lookup succeeded.
     */
    bool take(uint32_t &address)
    {
        const bool success = success_;
        address = success ? address_ : 0;
        state_.store(State::Idle);
        return success;
    }

    /**
     * Gives up on the request after a timeout or queueing failure. Caller side.
     *
     * A queued or running request becomes Abandoned and is released later by
     * workerStart() or workerFinish(). A completed request is released at once.
     */
    void abandon()
    {
        State state = state_.load();
        while (state == State::Queued || state == State::Running)
        {
            if (state_.compare_exchange_weak(state, State::Abandoned))
            {
                return;
            }
        }
        if (state == State::Complete)
        {
            state_.store(State::Idle);
        }
    }
private:
    std::atomic<State> state_{State::Idle};
    char name_[256] = {};
    uint32_t address_ = 0;
    bool success_ = false;
};
} // namespace BridgeDns
