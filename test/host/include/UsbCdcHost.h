/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "Arduino.h"
#include "freertos/semphr.h"

/**
 * Host-test stand-in for lib/UsbCdcHost/UsbCdcHost.h. Provides only the
 * members DeviceManager uses, with the same signatures. It runs no tasks and
 * performs no USB I/O. Tests drive it through the simulate*() helpers and
 * inspect the recorded commands. Callbacks run synchronously on the calling
 * thread.
 */
class UsbCdcHost
{
public:
    using DeviceCb = void (*)();
    using LineCb = void (*)(const String &);
    using RawCb = void (*)(const uint8_t *, size_t);

    /**
     * Stores the connect and disconnect callbacks.
     *
     * @param on_connected Called by simulateConnect(). May be null.
     * @param on_disconnected Called by simulateDisconnect(). May be null.
     */
    void setDeviceCallbacks(DeviceCb on_connected, DeviceCb on_disconnected)
    {
        on_connected_ = on_connected;
        on_disconnected_ = on_disconnected;
    }

    /**
     * Stores the line callback.
     *
     * @param on_line Called by simulateLine(). May be null.
     */
    void setLineCallback(LineCb on_line)
    {
        on_line_ = on_line;
    }

    /**
     * Stores the raw RX callback. The shim never calls it.
     *
     * @param on_raw Raw callback. May be null.
     */
    void setRawCallback(RawCb on_raw)
    {
        on_raw_ = on_raw;
    }

    /**
     * Stores a copy of the VID/PID allowlist. The shim does not use it.
     *
     * @param filters VID/PID pairs.
     */
    void setVidPidFilters(const std::vector<std::pair<uint16_t, uint16_t>> &filters)
    {
        filters_ = filters;
    }

    /**
     * Records a command instead of queuing it for USB. The unnamed third
     * parameter (bulk OUT timeout in ms in the real host) is ignored.
     *
     * @param cmd Command text.
     * @param append_crlf Appends "\r\n" to the recorded text when true.
     * @return false once after rejectNextSend(), otherwise true.
     */
    bool sendCommand(const String &cmd, bool append_crlf = true, uint32_t = 1000)
    {
        if (rejectNextSend_)
        {
            rejectNextSend_ = false;
            return false;
        }
        std::string text = cmd.c_str();
        if (append_crlf)
        {
            text += "\r\n";
        }
        sent_commands_.push_back(text);
        return true;
    }

    /**
     * @return true between simulateConnect() and simulateDisconnect().
     */
    bool isConnected() const
    {
        return connected_;
    }

    /**
     * @return true once simulateConnect() was called, or while connected.
     */
    bool hasObservedDevice() const
    {
        return observed_device_observed_ || connected_;
    }

    /**
     * @return VID passed to the last simulateConnect(), 0 before the first.
     */
    uint16_t connectedVid() const
    {
        return connected_vid_;
    }

    /**
     * @return PID passed to the last simulateConnect(), 0 before the first.
     */
    uint16_t connectedPid() const
    {
        return connected_pid_;
    }

    /**
     * Counts a restart request. Starts nothing.
     *
     * @return false after rejectRestart(), otherwise true.
     */
    bool requestRestart()
    {
        ++restartRequests_;
        return acceptRestart_;
    }

    /**
     * Makes every later requestRestart() return false.
     */
    void rejectRestart()
    {
        acceptRestart_ = false;
    }

    /**
     * Makes the next sendCommand() return false without recording it.
     */
    void rejectNextSend()
    {
        rejectNextSend_ = true;
    }

    /**
     * @return Always true, like the real host.
     */
    bool restartRunsInBackground() const
    {
        return true;
    }

    /**
     * Marks the device as observed and connected and calls the connect
     * callback.
     *
     * @param vid Vendor ID to report. Defaults to a synthetic value.
     * @param pid Product ID to report. Defaults to a synthetic value.
     */
    void simulateConnect(uint16_t vid = 0x0483, uint16_t pid = 0x5740)
    {
        observed_device_observed_ = true;
        connected_ = true;
        connected_vid_ = vid;
        connected_pid_ = pid;
        if (on_connected_)
        {
            on_connected_();
        }
    }

    /**
     * Marks the device as disconnected and calls the disconnect callback.
     * Keeps the last VID/PID, unlike the real host.
     */
    void simulateDisconnect()
    {
        connected_ = false;
        if (on_disconnected_)
        {
            on_disconnected_();
        }
    }

    /**
     * Delivers one received line to the line callback.
     *
     * @param line Line text without terminator.
     */
    void simulateLine(const String &line)
    {
        if (on_line_)
        {
            on_line_(line);
        }
    }

    /**
     * @return Commands recorded by sendCommand(), oldest first. The reference
     *         stays valid for the lifetime of the shim.
     */
    const std::vector<std::string> &sentCommands() const
    {
        return sent_commands_;
    }

    /**
     * @return Number of requestRestart() calls, accepted or not.
     */
    unsigned restartRequests() const
    {
        return restartRequests_;
    }

private:
    DeviceCb on_connected_ = nullptr;
    DeviceCb on_disconnected_ = nullptr;
    LineCb on_line_ = nullptr;
    RawCb on_raw_ = nullptr;
    std::vector<std::pair<uint16_t, uint16_t>> filters_;
    std::vector<std::string> sent_commands_;
    bool connected_ = false;
    bool observed_device_observed_ = false;
    bool acceptRestart_ = true;
    bool rejectNextSend_ = false;
    unsigned restartRequests_ = 0;
    uint16_t connected_vid_ = 0;
    uint16_t connected_pid_ = 0;
};
