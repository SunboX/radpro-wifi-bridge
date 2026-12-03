// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <DeviceManager.h>
#include <cstdio>
#include <time.h>
#include "DeviceManagerStateLock.h"

// DeviceManager connection lifecycle, command queue, timeouts and retries.
// Reply parsing lives in DeviceManagerReplies.cpp.

namespace
{
using DeviceManagerInternal::StateLockGuard;

/** Delay before the first `GET deviceId` after enable or attach (ms). */
constexpr uint32_t DEVICE_ID_INITIAL_DELAY_MS = 100;
/** Delay before a retried request or a re-synchronization identity probe (ms). */
constexpr uint32_t DEVICE_ID_RETRY_DELAY_MS = 250;
/** Delay before re-sending a command whose USB write failed (ms). */
constexpr uint32_t COMMAND_ENQUEUE_RETRY_MS = 50;
/** Reply timeout applied to every in-flight command, not only DeviceId (ms). */
constexpr uint32_t DEVICE_ID_RESPONSE_TIMEOUT_MS = 12000;
/** DeviceId retries after the first attempt (5 attempts in total). */
constexpr uint8_t DEVICE_ID_MAX_RETRY = 4;
} // namespace

DeviceManager *DeviceManager::instance_ = nullptr;

void DeviceManager::HandleConnected()
{
    if (instance_)
    {
        instance_->onConnected();
    }
}

void DeviceManager::HandleDisconnected()
{
    if (instance_)
    {
        instance_->onDisconnected();
    }
}

void DeviceManager::HandleLine(const String &line)
{
    if (instance_)
    {
        instance_->onLine(line);
    }
}

void DeviceManager::HandleRaw(const uint8_t *data, size_t len)
{
    if (instance_)
    {
        instance_->onRaw(data, len);
    }
}

DeviceManager::DeviceManager(UsbCdcHost &host)
    : host_(host)
{
    instance_ = this;
    state_mutex_ = xSemaphoreCreateMutex();
}

void DeviceManager::begin(uint16_t vid, uint16_t pid)
{
    begin(std::vector<std::pair<uint16_t, uint16_t>>{{vid, pid}});
}

void DeviceManager::begin(const std::vector<std::pair<uint16_t, uint16_t>> &vid_pid_allowlist)
{
    StateLockGuard lock(state_mutex_);
    instance_ = this;

    host_.setDeviceCallbacks(&DeviceManager::HandleConnected, &DeviceManager::HandleDisconnected);
    host_.setLineCallback(&DeviceManager::HandleLine);
    host_.setRawCallback(&DeviceManager::HandleRaw);

    host_.setVidPidFilters(vid_pid_allowlist);

    enabled_ = false;
    device_id_logged_ = false;
    device_details_logged_ = false;
    synchronizing_replies_ = false;
    known_device_id_ = String();
    awaiting_response_ = false;
    has_current_command_ = false;
    command_queue_.clear();
}

void DeviceManager::setRawLogging(bool enabled)
{
    raw_logging_enabled_ = enabled;
}

void DeviceManager::toggleRawLogging()
{
    raw_logging_enabled_ = !raw_logging_enabled_;
}

void DeviceManager::start()
{
    enable(true);
}

void DeviceManager::stop()
{
    enable(false);
}

void DeviceManager::enable(bool active)
{
    StateLockGuard lock(state_mutex_);
    if (enabled_ == active)
    {
        return;
    }

    enabled_ = active;
    synchronizing_replies_ = false;
    known_device_id_ = String();

    command_queue_.clear();
    awaiting_response_ = false;
    has_current_command_ = false;
    device_id_logged_ = false;
    device_details_logged_ = false;
    current_command_ = PendingCommand{};

    if (enabled_)
    {
        scheduleDeviceId(DEVICE_ID_INITIAL_DELAY_MS, true);
        processQueue();
    }
}

void DeviceManager::requestStats()
{
    StateLockGuard lock(state_mutex_);
    if (!enabled_ || !host_.isConnected() || !device_id_logged_)
    {
        return;
    }

    if (!isCommandPending("GET devicePower") && (!awaiting_response_ || current_command_.command != "GET devicePower"))
    {
        enqueueCommand("GET devicePower", CommandType::DevicePower, 0, false);
    }
    if (!isCommandPending("GET tubePulseCount") && (!awaiting_response_ || current_command_.command != "GET tubePulseCount"))
    {
        enqueueCommand("GET tubePulseCount", CommandType::TubePulseCount, 0, false);
    }
    if (!isCommandPending("GET tubeRate") && (!awaiting_response_ || current_command_.command != "GET tubeRate"))
    {
        enqueueCommand("GET tubeRate", CommandType::TubeRate, 0, false);
    }
    if (!isCommandPending("GET deviceBatteryVoltage") && (!awaiting_response_ || current_command_.command != "GET deviceBatteryVoltage"))
    {
        enqueueCommand("GET deviceBatteryVoltage", CommandType::DeviceBatteryVoltage, 0, false);
    }

    processQueue();
}

void DeviceManager::requestRandomData()
{
    StateLockGuard lock(state_mutex_);
    if (!enabled_ || !host_.isConnected() || synchronizing_replies_)
    {
        return;
    }
    if (!isCommandPending("GET randomData"))
    {
        enqueueCommand("GET randomData", CommandType::RandomData, 0, true);
    }
    processQueue();
}

void DeviceManager::requestDataLog(const String &args)
{
    StateLockGuard lock(state_mutex_);
    if (!enabled_ || !host_.isConnected() || synchronizing_replies_)
    {
        return;
    }
    String cmd = "GET datalog";
    if (args.length())
    {
        cmd += " ";
        cmd += args;
    }
    enqueueCommand(cmd, CommandType::DataLog, 0, true);
    processQueue();
}

void DeviceManager::loop()
{
    StateLockGuard lock(state_mutex_);
    if (!enabled_)
    {
        return;
    }

    if (!host_.isConnected())
    {
        if (line_handler_ && (awaiting_response_ || has_current_command_ || !command_queue_.empty()))
        {
            line_handler_(String("USB not connected; clearing pending commands. queued=") + command_queue_.size());
        }
        awaiting_response_ = false;
        has_current_command_ = false;
        current_command_ = PendingCommand{};
        command_queue_.clear();
        return;
    }

    if (awaiting_response_)
    {
        if (!has_current_command_ || !current_command_.command.length())
        {
            awaiting_response_ = false;
            has_current_command_ = false;
            current_command_ = PendingCommand{};
            processQueue();
            return;
        }

        // Unsigned elapsed time: wraparound-safe.
        if ((millis() - last_request_ms_) > DEVICE_ID_RESPONSE_TIMEOUT_MS)
        {
            if (line_handler_)
            {
                String cmdLabel = current_command_.command.length()
                                      ? current_command_.command
                                      : String("type=") + String(static_cast<int>(current_command_.type));
                line_handler_(String("Command timeout: ") + cmdLabel + " retry=" + current_command_.retry);
            }

            if (current_command_.type == CommandType::DeviceId && !device_id_logged_ && current_command_.retry == 0 && !initial_deviceid_recovery_done_)
            {
                // First DeviceId timeout immediately after attach: force a single host restart to re-enumerate cleanly.
                initial_deviceid_recovery_done_ = true;
                if (line_handler_)
                {
                    line_handler_(synchronizing_replies_
                        ? String("USB reply synchronization timed out; restarting USB host once.")
                        : String("DeviceId timed out immediately after attach; restarting USB host once."));
                }
                // Teardown waits for CDC callbacks that also take state_mutex_.
                if (host_.requestRestart())
                {
                    awaiting_response_ = false;
                    has_current_command_ = false;
                    command_queue_.clear();
                    current_command_ = PendingCommand{};
                    return;
                }
                if (line_handler_)
                {
                    line_handler_(String("Could not schedule USB host restart; retrying detector identity."));
                }
            }
            if (current_command_.type == CommandType::DeviceId)
            {
                handleError();
            }
            else
            {
                synchronizeReplies();
            }
        }
        return;
    }

    processQueue();
}

void DeviceManager::onConnected()
{
    StateLockGuard lock(state_mutex_);
    synchronizing_replies_ = false;
    known_device_id_ = String();
    device_id_logged_ = false;
    device_details_logged_ = false;
    initial_deviceid_recovery_done_ = false;
    awaiting_response_ = false;
    has_current_command_ = false;
    command_queue_.clear();
    current_command_ = PendingCommand{};

    if (enabled_)
    {
        scheduleDeviceId(DEVICE_ID_INITIAL_DELAY_MS, true);
    }

    if (line_handler_)
    {
        char buf[80];
        snprintf(buf, sizeof(buf), "USB device CONNECTED (VID=0x%04X PID=0x%04X)",
                 host_.connectedVid(), host_.connectedPid());
        line_handler_(String(buf));
    }

    processQueue();
}

void DeviceManager::onDisconnected()
{
    StateLockGuard lock(state_mutex_);
    synchronizing_replies_ = false;
    known_device_id_ = String();
    device_id_logged_ = false;
    device_details_logged_ = false;
    awaiting_response_ = false;
    has_current_command_ = false;
    current_command_ = PendingCommand{};
    command_queue_.clear();
    device_sensitivity_cpm_per_uSv_ = 0.0f;

    if (enabled_)
    {
        scheduleDeviceId(DEVICE_ID_INITIAL_DELAY_MS, true);
    }

    if (line_handler_)
    {
        line_handler_(String("USB device DISCONNECTED"));
    }
}

void DeviceManager::onRaw(const uint8_t *data, size_t len)
{
    if (!raw_logging_enabled_ || !raw_handler_)
    {
        return;
    }
    raw_handler_(data, len);
}

void DeviceManager::scheduleDeviceId(uint32_t delay_ms, bool announce)
{
    enqueueCommand("GET deviceId", CommandType::DeviceId, delay_ms, announce);
}

void DeviceManager::enqueueCommand(const String &cmd, CommandType type, uint32_t delay_ms, bool announce)
{
    PendingCommand entry;
    entry.command = cmd;
    entry.type = type;
    entry.announce = announce;
    // May wrap; processQueue() compares it as a signed difference.
    entry.ready_ms = millis() + delay_ms;
    command_queue_.push_back(entry);
}

bool DeviceManager::isCommandPending(const String &cmd) const
{
    if (has_current_command_ && current_command_.command == cmd)
    {
        return true;
    }
    for (const auto &entry : command_queue_)
    {
        if (entry.command == cmd)
        {
            return true;
        }
    }
    return false;
}

void DeviceManager::processQueue()
{
    if (awaiting_response_)
    {
        return;
    }

    const unsigned long now = millis();
    // Due checks use the signed difference to ready_ms, which stays correct
    // across the millis() wraparound for delays below ~24.8 days.
    if (has_current_command_)
    {
        if (static_cast<long>(now - current_command_.ready_ms) >= 0)
        {
            issueCurrentCommand();
        }
        return;
    }
    if (command_queue_.empty())
    {
        return;
    }

    for (auto it = command_queue_.begin(); it != command_queue_.end(); ++it)
    {
        if (synchronizing_replies_ && it->type != CommandType::DeviceId)
        {
            continue;
        }
        if (static_cast<long>(now - it->ready_ms) >= 0)
        {
            current_command_ = *it;
            command_queue_.erase(it);
            has_current_command_ = true;
            issueCurrentCommand();
            break;
        }
    }
}

void DeviceManager::issueCurrentCommand()
{
    if (!has_current_command_ || !host_.isConnected())
    {
        return;
    }

    if (current_command_.announce && verbose_logging_enabled_ && line_handler_)
    {
        line_handler_(String("-> Queue: ") + current_command_.command);
    }

    // One request per transaction, including identity probes. Sending multiple
    // terminator variants at once leaves extra replies in the following batch.
    if (!host_.sendCommand(current_command_.command, true))
    {
        // Nothing reached the wire. Keep this command in order and retry from loop().
        current_command_.ready_ms = millis() + COMMAND_ENQUEUE_RETRY_MS;
        return;
    }

    last_queued_type_ = current_command_.type;
    awaiting_response_ = true;
    last_request_ms_ = millis();
}

void DeviceManager::handleSuccess()
{
    awaiting_response_ = false;
    has_current_command_ = false;
    current_command_ = PendingCommand{};
    processQueue();
}

void DeviceManager::synchronizeReplies()
{
    const CommandType failedType = current_command_.type;
    awaiting_response_ = false;
    has_current_command_ = false;
    current_command_ = PendingCommand{};
    command_queue_.clear();
    device_id_logged_ = false;
    device_details_logged_ = false;
    device_sensitivity_cpm_per_uSv_ = 0.0f;
    synchronizing_replies_ = true;
    if (line_handler_)
    {
        line_handler_(String("USB reply synchronization lost; discarding late replies until detector identity is verified."));
    }
    emitResult(failedType, String(), false);
    // The serial stream is ordered. The distinctive identity response comes
    // after the expired command's replies; never advance through numeric
    // commands by guessing which late OK value belongs to which request.
    scheduleDeviceId(DEVICE_ID_RETRY_DELAY_MS, true);
    processQueue();
}

void DeviceManager::handleError()
{
    awaiting_response_ = false;
    bool retryScheduled = false;

    if (!has_current_command_ || !current_command_.command.length())
    {
        has_current_command_ = false;
        current_command_ = PendingCommand{};
        processQueue();
        return;
    }

    // If the device dropped mid-command, just reset state quietly.
    if (!host_.isConnected())
    {
        has_current_command_ = false;
        current_command_ = PendingCommand{};
        command_queue_.clear();
        return;
    }

    if (current_command_.type == CommandType::DeviceId && current_command_.retry < DEVICE_ID_MAX_RETRY)
    {
        PendingCommand retry = current_command_;
        retry.retry++;
        retry.ready_ms = millis() + DEVICE_ID_RETRY_DELAY_MS;
        command_queue_.insert(command_queue_.begin(), retry);
        retryScheduled = true;
        if (line_handler_)
        {
            line_handler_(String("Retrying DeviceId (attempt ") + String(retry.retry + 1) + "/" + String(DEVICE_ID_MAX_RETRY + 1) + ")");
        }
    }
    else if ((current_command_.type == CommandType::TubePulseCount || current_command_.type == CommandType::TubeRate ||
              current_command_.type == CommandType::DevicePower ||
              current_command_.type == CommandType::DeviceBatteryVoltage || current_command_.type == CommandType::DeviceBatteryPercent) &&
             current_command_.retry < 1)
    {
        PendingCommand retry = current_command_;
        retry.retry++;
        retry.ready_ms = millis() + DEVICE_ID_RETRY_DELAY_MS;
        command_queue_.push_back(retry);
        retryScheduled = true;
    }
    else if (line_handler_ && device_id_logged_ &&
             current_command_.type != CommandType::TubePulseCount &&
             current_command_.type != CommandType::TubeRate &&
             current_command_.type != CommandType::DevicePower &&
             current_command_.type != CommandType::DeviceBatteryVoltage &&
             current_command_.type != CommandType::DeviceBatteryPercent)
    {
        line_handler_(String("Command failed: ") + current_command_.command);
    }

    if (!retryScheduled)
    {
        emitResult(current_command_.type, String(), false);
    }

    has_current_command_ = false;
    current_command_ = PendingCommand{};
    processQueue();
}

void DeviceManager::emitResult(CommandType type, const String &value, bool success)
{
    if (command_result_handler_)
    {
        command_result_handler_(type, value, success);
    }
}

const char *DeviceManager::commandTypeName(CommandType type)
{
    switch (type)
    {
    case CommandType::DeviceId:
        return "DeviceId";
    case CommandType::DeviceModel:
        return "DeviceModel";
    case CommandType::DeviceFirmware:
        return "DeviceFirmware";
    case CommandType::DeviceLocale:
        return "DeviceLocale";
    case CommandType::DevicePower:
        return "DevicePower";
    case CommandType::DeviceBatteryVoltage:
        return "DeviceBatteryVoltage";
    case CommandType::DeviceBatteryPercent:
        return "DeviceBatteryPercent";
    case CommandType::DeviceTime:
        return "DeviceTime";
    case CommandType::DeviceTimeZone:
        return "DeviceTimeZone";
    case CommandType::DeviceSensitivity:
        return "DeviceSensitivity";
    case CommandType::TubeTime:
        return "TubeTime";
    case CommandType::TubePulseCount:
        return "TubePulseCount";
    case CommandType::TubeRate:
        return "TubeRate";
    case CommandType::TubeDoseRate:
        return "TubeDoseRate";
    case CommandType::TubeDeadTime:
        return "TubeDeadTime";
    case CommandType::TubeDeadTimeCompensation:
        return "TubeDeadTimeCompensation";
    case CommandType::TubeHVFrequency:
        return "TubeHVFrequency";
    case CommandType::TubeHVDutyCycle:
        return "TubeHVDutyCycle";
    case CommandType::RandomData:
        return "RandomData";
    case CommandType::DataLog:
        return "DataLog";
    case CommandType::Generic:
        return "Generic";
    }
    return "Unknown";
}
