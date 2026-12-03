// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

// Rad Pro reply parsing for DeviceManager. See DeviceManager.cpp for the
// connection lifecycle, command queue and retry handling.

#include <DeviceManager.h>
#include <time.h>
#include "DeviceManagerStateLock.h"

namespace
{
using DeviceManagerInternal::StateLockGuard;

// Unsolicited status line some Rad Pro builds print periodically; it never
// answers a request.
constexpr const char *DEVICE_KEEPALIVE_LINE = "Main loop is running.";

/**
 * Extracts the value of a Rad Pro reply. Per the Rad Pro protocol a successful
 * reply is `OK <value>`; some detectors answer pulse count and rate queries
 * with the bare value, which callers opt into.
 *
 * @param trimmed        Reply line with surrounding whitespace removed.
 * @param allowBareValue True to accept a line without the `OK ` prefix as the
 *                       value itself. Defaults to false.
 * @return Trimmed value, or an empty string when the line is not a reply of
 *         the accepted form.
 */
String extractPayload(const String &trimmed, bool allowBareValue = false)
{
    if (trimmed.startsWith("OK "))
    {
        String value = trimmed.substring(3);
        value.trim();
        return value;
    }
    if (allowBareValue)
    {
        String value = trimmed;
        value.trim();
        return value;
    }
    return String();
}

/**
 * Validates a numeric reply value without locale or exponent handling, so
 * text replies and partial lines are never mistaken for numbers.
 *
 * @param value        Candidate value.
 * @param allowDecimal True to accept a single '.' anywhere in the value.
 * @param allowSign    True to accept a leading '+' or '-'. Defaults to false.
 * @return True when @p value contains at least one digit and only the
 *         characters permitted by the flags.
 */
bool isStrictNumericString(const String &value, bool allowDecimal, bool allowSign = false)
{
    if (!value.length())
    {
        return false;
    }

    bool sawDigit = false;
    bool sawDecimal = false;
    for (size_t i = 0; i < value.length(); ++i)
    {
        char c = value[i];
        if (c >= '0' && c <= '9')
        {
            sawDigit = true;
            continue;
        }
        if (allowDecimal && c == '.' && !sawDecimal)
        {
            sawDecimal = true;
            continue;
        }
        if (allowSign && i == 0 && (c == '-' || c == '+'))
        {
            continue;
        }
        return false;
    }
    return sawDigit;
}

/**
 * @param value Candidate value.
 * @return True when @p value consists of decimal digits only.
 */
bool isUnsignedIntegerString(const String &value)
{
    return isStrictNumericString(value, false, false);
}

/**
 * @param value     Candidate value.
 * @param allowSign True to accept a leading '+' or '-'. Defaults to false.
 * @return True when @p value is a plain decimal number (digits with at most
 *         one '.').
 */
bool isDecimalString(const String &value, bool allowSign = false)
{
    return isStrictNumericString(value, true, allowSign);
}
} // namespace

void DeviceManager::onLine(const String &line)
{
    StateLockGuard lock(state_mutex_);
    if (verbose_logging_enabled_ && line_handler_)
    {
        line_handler_(String("<- Line: ") + line);
    }

    if (!awaiting_response_ || !has_current_command_)
    {
        return;
    }

    String trimmed = line;
    trimmed.trim();

    if (trimmed.equalsIgnoreCase(DEVICE_KEEPALIVE_LINE))
    {
        return;
    }

    if (trimmed.equalsIgnoreCase("ERROR"))
    {
        // An error may also belong to the timed-out command. Only an identity
        // reply establishes a new boundary while resynchronizing.
        if (!synchronizing_replies_)
        {
            handleError();
        }
        return;
    }

    switch (current_command_.type)
    {
    // Text-valued types are never requested directly; any line completes them.
    case CommandType::DeviceModel:
    case CommandType::DeviceFirmware:
    case CommandType::DeviceLocale:
    case CommandType::DeviceBatteryPercent:
    case CommandType::TubeDoseRate:
        handleSuccess();
        break;
    case CommandType::DeviceId:
    {
        // Rad Pro `GET deviceId` reply: `OK <model>;<firmware>/<locale>;<deviceId>`.
        // A reply with a single ';' is accepted as `<model>;<deviceId>`.
        if (!trimmed.startsWith("OK "))
        {
            return;
        }

        String payload = trimmed.substring(3);
        int firstSemi = payload.indexOf(';');
        int secondSemi = (firstSemi >= 0) ? payload.indexOf(';', firstSemi + 1) : -1;
        String deviceId;

        // Numeric OK replies are not identity responses and must never release
        // the synchronization barrier, including during initial connection.
        if (firstSemi <= 0)
        {
            return;
        }
        deviceId = payload.substring(secondSemi > firstSemi ? secondSemi + 1 : firstSemi + 1);
        deviceId.trim();
        if (!deviceId.length() ||
            (synchronizing_replies_ && known_device_id_.length() && deviceId != known_device_id_))
        {
            return;
        }

        if (synchronizing_replies_ && line_handler_)
        {
            line_handler_(String("USB reply synchronization complete; detector identity verified."));
        }
        synchronizing_replies_ = false;
        known_device_id_ = deviceId;

        if (!device_id_logged_ && line_handler_)
        {
            line_handler_(String("Device ID: ") + deviceId);
        }
        device_id_logged_ = true;
        emitResult(CommandType::DeviceId, deviceId, true);

        if (!device_details_logged_)
        {
            String model;
            String firmware;
            String locale;

            if (firstSemi > 0)
            {
                model = payload.substring(0, firstSemi);
                model.trim();
            }

            if (secondSemi > firstSemi && secondSemi > 0)
            {
                String firmwareLocale = payload.substring(firstSemi + 1, secondSemi);
                firmwareLocale.trim();
                int slash = firmwareLocale.indexOf('/');
                if (slash >= 0)
                {
                    firmware = firmwareLocale.substring(0, slash);
                    firmware.trim();
                    locale = firmwareLocale.substring(slash + 1);
                    locale.trim();
                }
                else
                {
                    firmware = firmwareLocale;
                }
            }

            if (line_handler_)
            {
                if (model.length())
                {
                    line_handler_(String("Device Model: ") + model);
                }
                if (firmware.length())
                {
                    line_handler_(String("Firmware: ") + firmware);
                }
                if (locale.length())
                {
                    line_handler_(String("Locale: ") + locale);
                }
            }

            if (model.length())
            {
                emitResult(CommandType::DeviceModel, model, true);
            }
            if (firmware.length())
            {
                emitResult(CommandType::DeviceFirmware, firmware, true);
            }
            if (locale.length())
            {
                emitResult(CommandType::DeviceLocale, locale, true);
            }

            device_details_logged_ = true;
        }

        // A verified identity starts a fresh session: read the static settings once.
        enqueueCommand("GET devicePower", CommandType::DevicePower, 0, true);
        enqueueCommand("GET deviceBatteryVoltage", CommandType::DeviceBatteryVoltage, 0, true);
        enqueueCommand("GET deviceTime", CommandType::DeviceTime, 0, true);
        enqueueCommand("GET deviceTimeZone", CommandType::DeviceTimeZone, 0, true);
        enqueueCommand("GET tubeTime", CommandType::TubeTime, 0, true);
        enqueueCommand("GET tubeSensitivity", CommandType::DeviceSensitivity, 0, true);
        enqueueCommand("GET tubeDeadTime", CommandType::TubeDeadTime, 0, true);
        enqueueCommand("GET tubeDeadTimeCompensation", CommandType::TubeDeadTimeCompensation, 0, true);

        handleSuccess();
        break;
    }
    case CommandType::DevicePower:
    {
        String value = extractPayload(trimmed);
        if (value != "0" && value != "1")
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Device Power: ") + (value == "1" ? "ON" : "OFF"));
        }
        emitResult(CommandType::DevicePower, value, true);
        handleSuccess();
        break;
    }
    case CommandType::DeviceBatteryVoltage:
    {
        String value = extractPayload(trimmed);
        if (!isDecimalString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Battery Voltage: ") + value + " V");
        }
        emitResult(CommandType::DeviceBatteryVoltage, value, true);

        // Linear single-cell Li-ion estimate: 3.0 V = 0 %, 4.2 V = 100 %, clamped.
        float voltage = value.toFloat();
        float percent = (voltage - 3.0f) * (100.0f / (4.2f - 3.0f));
        if (percent < 0.0f)
        {
            percent = 0.0f;
        }
        if (percent > 100.0f)
        {
            percent = 100.0f;
        }
        uint8_t percentInt = static_cast<uint8_t>(percent + 0.5f);
        if (line_handler_)
        {
            line_handler_(String("Battery Percent: ") + percentInt + " %");
        }
        emitResult(CommandType::DeviceBatteryPercent, String(percentInt), true);
        handleSuccess();
        break;
    }
    case CommandType::DeviceTime:
    {
        String value = extractPayload(trimmed);
        if (!isUnsignedIntegerString(value))
        {
            return;
        }
        if (line_handler_)
        {
            time_t ts = static_cast<time_t>(value.toInt());
            struct tm tm_info;
            gmtime_r(&ts, &tm_info);
            char buf[32];
            strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", &tm_info);
            line_handler_(String("Device Time: ") + buf + " (" + value + ")");
        }
        emitResult(CommandType::DeviceTime, value, true);
        handleSuccess();
        break;
    }
    case CommandType::DeviceTimeZone:
    {
        String zone = extractPayload(trimmed);
        if (!isDecimalString(zone, true))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Device Time Zone: ") + zone);
        }
        emitResult(CommandType::DeviceTimeZone, zone, true);
        handleSuccess();
        break;
    }
    case CommandType::DeviceSensitivity:
    {
        String sens = extractPayload(trimmed);
        if (!isDecimalString(sens))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Tube Sensitivity: ") + sens + " cpm/µSv/h");
        }
        emitResult(CommandType::DeviceSensitivity, sens, true);
        device_sensitivity_cpm_per_uSv_ = sens.toFloat();
        handleSuccess();
        break;
    }
    case CommandType::TubeTime:
    {
        String value = extractPayload(trimmed);
        if (!isUnsignedIntegerString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Tube Lifetime: ") + value + " s");
        }
        emitResult(CommandType::TubeTime, value, true);
        handleSuccess();
        break;
    }
    case CommandType::TubePulseCount:
    {
        String value = extractPayload(trimmed, true);
        if (!isUnsignedIntegerString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Tube Pulse Count: ") + value);
        }
        emitResult(CommandType::TubePulseCount, value, true);
        handleSuccess();
        break;
    }
    case CommandType::TubeRate:
    {
        String value = extractPayload(trimmed, true);
        if (!isDecimalString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Tube Rate: ") + value + " cpm");
        }
        emitResult(CommandType::TubeRate, value, true);

        float rate = value.toFloat();
        if (rate >= 0.0f)
        {
            float sensitivity = device_sensitivity_cpm_per_uSv_;
            if (sensitivity > 0.0f)
            {
                float dose = rate / sensitivity;
                if (line_handler_)
                {
                    line_handler_(String("Dose Rate: ") + String(dose, 5) + " µSv/h");
                }
                emitResult(CommandType::TubeDoseRate, String(dose, 5), true);
            }
        }
        handleSuccess();
        break;
    }
    case CommandType::TubeDeadTime:
    {
        String value = extractPayload(trimmed);
        if (!isDecimalString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Tube Dead Time: ") + value + " s");
        }
        emitResult(CommandType::TubeDeadTime, value, true);
        handleSuccess();
        break;
    }
    case CommandType::TubeDeadTimeCompensation:
    {
        String value = extractPayload(trimmed);
        if (!isDecimalString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("Dead Time Compensation: ") + value + " s");
        }
        emitResult(CommandType::TubeDeadTimeCompensation, value, true);
        handleSuccess();
        break;
    }
    case CommandType::TubeHVFrequency:
    {
        String value = extractPayload(trimmed);
        if (!isDecimalString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("HV Frequency: ") + value + " Hz");
        }
        emitResult(CommandType::TubeHVFrequency, value, true);
        handleSuccess();
        break;
    }
    case CommandType::TubeHVDutyCycle:
    {
        String value = extractPayload(trimmed);
        if (!isDecimalString(value))
        {
            return;
        }
        if (line_handler_)
        {
            line_handler_(String("HV Duty Cycle: ") + value);
        }
        emitResult(CommandType::TubeHVDutyCycle, value, true);
        handleSuccess();
        break;
    }
    case CommandType::RandomData:
    {
        if (trimmed.startsWith("OK "))
        {
            String value = trimmed.substring(3);
            value.trim();
            if (line_handler_)
            {
                line_handler_(String("Random Data: ") + value);
            }
            emitResult(CommandType::RandomData, value, true);
        }
        handleSuccess();
        break;
    }
    case CommandType::DataLog:
    {
        if (trimmed.startsWith("OK "))
        {
            String value = trimmed.substring(3);
            if (line_handler_)
            {
                line_handler_(String("Data Log: ") + value);
            }
            emitResult(CommandType::DataLog, value, true);
        }
        handleSuccess();
        break;
    }
    case CommandType::Generic:
    {
        if (line_handler_)
        {
            line_handler_(String("") + current_command_.command + " -> " + trimmed);
        }
        handleSuccess();
        break;
    }
    }
}
