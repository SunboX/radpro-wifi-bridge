/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// Caller serializes access. Only the selected unit needs averaging history;
// the latest reading of either unit remains available for a test upload.
class SafecastSampleBuffer
{
public:
    static constexpr size_t kCapacity = 1024;
    struct Snapshot
    {
        bool collecting, doseUnit, hasCpm, hasDose;
        size_t count;
        uint32_t capacityDrops;
        float latestCpm, latestDose;
    };

    /**
     * Sets the averaging mode and window.
     *
     * Clears the history (not the latest readings) when collection is off or
     * any setting changes, so an average never mixes units or windows.
     *
     * @param collecting true to record history for averaging.
     * @param doseUnit true to average dose rate (µSv/h), false for CPM.
     * @param windowMs Averaging window in milliseconds.
     */
    void configure(bool collecting, bool doseUnit, uint32_t windowMs)
    {
        if (!collecting || collecting_ != collecting || doseUnit_ != doseUnit || windowMs_ != windowMs)
        {
            clearHistory();
        }
        collecting_ = collecting;
        doseUnit_ = doseUnit;
        windowMs_ = windowMs;
    }

    /**
     * Records a detector reading.
     *
     * Always updates the latest value of its unit. Adds it to the history
     * only while collecting and when the unit matches the configured one.
     * When the history is full the oldest sample is dropped and counted in
     * `capacityDrops`.
     *
     * @param doseUnit true for a dose rate in µSv/h, false for CPM.
     * @param value Reading in that unit.
     * @param now Current time in milliseconds (`millis()`).
     */
    void observe(bool doseUnit, float value, uint32_t now)
    {
        if (doseUnit)
        {
            latestDose_ = value;
            hasDose_ = true;
        }
        else
        {
            latestCpm_ = value;
            hasCpm_ = true;
        }
        if (!collecting_ || doseUnit != doseUnit_)
        {
            return;
        }
        prune(now);
        if (count_ == kCapacity)
        {
            pop();
            ++capacityDrops_;
        }
        samples_[(head_ + count_) % kCapacity] = {now, value};
        ++count_;
        sum_ += value;
    }

    /**
     * Computes the mean of the samples inside the window.
     *
     * Drops samples older than the window first.
     *
     * @param now Current time in milliseconds (`millis()`).
     * @param value Receives the mean on success; unchanged otherwise.
     * @return false if no sample is inside the window.
     */
    bool average(uint32_t now, float &value)
    {
        prune(now);
        if (!count_)
        {
            return false;
        }
        value = static_cast<float>(sum_ / count_);
        return true;
    }

    /**
     * Returns the most recent reading of a unit.
     *
     * @param doseUnit true for dose rate (µSv/h), false for CPM.
     * @param value Receives the reading on success; unchanged otherwise.
     * @return false if no reading of that unit has been observed since the
     *         last clear().
     */
    bool latest(bool doseUnit, float &value) const
    {
        if (doseUnit ? !hasDose_ : !hasCpm_)
        {
            return false;
        }
        value = doseUnit ? latestDose_ : latestCpm_;
        return true;
    }

    /**
     * Drops the history and marks both latest readings as unavailable.
     */
    void clear()
    {
        clearHistory();
        hasCpm_ = hasDose_ = false;
    }

    /**
     * Returns the buffer state for diagnostics.
     *
     * @return Copy of the mode flags, sample count, drop counter and latest
     *         readings.
     */
    Snapshot snapshot() const
    {
        return {collecting_, doseUnit_, hasCpm_, hasDose_, count_, capacityDrops_, latestCpm_, latestDose_};
    }

private:
    struct Sample
    {
        uint32_t at;
        float value;
    };
    std::array<Sample, kCapacity> samples_{};
    size_t head_ = 0, count_ = 0;
    double sum_ = 0;
    uint32_t windowMs_ = 0, capacityDrops_ = 0;
    bool collecting_ = false, doseUnit_ = false, hasCpm_ = false, hasDose_ = false;
    float latestCpm_ = 0, latestDose_ = 0;

    /**
     * Empties the ring buffer and resets the running sum and drop counter.
     */
    void clearHistory()
    {
        head_ = count_ = 0;
        sum_ = 0;
        capacityDrops_ = 0;
    }

    /**
     * Removes the oldest sample. Must only be called when `count_ > 0`.
     * Resets the running sum to exactly 0 when the buffer becomes empty to
     * discard accumulated floating-point error.
     */
    void pop()
    {
        sum_ -= samples_[head_].value;
        head_ = (head_ + 1) % kCapacity;
        if (--count_ == 0)
        {
            sum_ = 0;
        }
    }

    /**
     * Removes samples older than the window.
     *
     * The age `now - at` is computed in uint32_t, so it stays correct across
     * `millis()` wraparound.
     *
     * @param now Current time in milliseconds (`millis()`).
     */
    void prune(uint32_t now)
    {
        while (count_ && static_cast<uint32_t>(now - samples_[head_].at) > windowMs_)
        {
            pop();
        }
    }
};
