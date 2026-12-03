/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <Arduino.h>
#include <vector>

// Host-testable helpers for portal POST validation and settings-change logging (see portal_security_test.cpp).
namespace PortalSecurity
{
    /** Name of the form field that carries the CSRF token in every state-changing portal POST. */
    constexpr const char *kCsrfFieldName = "csrf";

    /**
     * Compares a submitted CSRF token with the expected one. The loop over all characters does not stop at the
     * first mismatch, so the time taken does not reveal how many leading characters matched.
     *
     * @param provided Token from the request.
     * @param expected Token issued by the portal.
     * @return true only if both tokens are non-empty, equally long, and identical.
     */
    inline bool isValidCsrfToken(const String &provided, const String &expected)
    {
        if (!provided.length() || !expected.length())
        {
            return false;
        }
        if (provided.length() != expected.length())
        {
            return false;
        }

        uint8_t diff = 0;
        for (size_t i = 0; i < provided.length(); ++i)
        {
            diff |= static_cast<uint8_t>(provided[i] ^ expected[i]);
        }
        return diff == 0;
    }

    /**
     * Lists the required request fields that are absent (exact, case-sensitive name match).
     *
     * @param required Field names that must be present; the pointers must stay valid during the call.
     * @param present Names of the fields in the request.
     * @return Missing field names in the order of @p required; empty if all are present.
     */
    inline std::vector<String> missingRequiredFields(const std::vector<const char *> &required,
                                                     const std::vector<String> &present)
    {
        std::vector<String> missing;
        for (const char *field : required)
        {
            bool found = false;
            for (const String &name : present)
            {
                if (name == field)
                {
                    found = true;
                    break;
                }
            }
            if (!found)
            {
                missing.emplace_back(field);
            }
        }
        return missing;
    }

    /**
     * Appends @p fieldName to @p changedFields if @p changed is true.
     *
     * @param changedFields List to extend.
     * @param fieldName Settings field name; copied into a String.
     * @param changed Whether the field changed.
     */
    inline void appendChangedField(std::vector<String> &changedFields, const char *fieldName, bool changed)
    {
        if (changed)
        {
            changedFields.emplace_back(fieldName);
        }
    }

    /**
     * @param fields Field names.
     * @return The names separated by commas without spaces; empty for an empty list.
     */
    inline String joinFieldNames(const std::vector<String> &fields)
    {
        String out;
        for (size_t i = 0; i < fields.size(); ++i)
        {
            if (i > 0)
            {
                out += ",";
            }
            out += fields[i];
        }
        return out;
    }

    /**
     * Logs a successful settings save. Only field names are logged, never values, so secrets stay out of the log.
     *
     * @param log Log sink.
     * @param route Portal route that saved the settings; nullptr is logged as "<unknown>".
     * @param clientIp Requesting client address; empty is logged as "<unknown>".
     * @param changedFields Names of the changed fields; empty is logged as "<none>".
     */
    inline void logConfigSave(Print &log, const char *route, const String &clientIp, const std::vector<String> &changedFields)
    {
        log.print("Config save via ");
        log.print(route ? route : "<unknown>");
        log.print(" from ");
        log.print(clientIp.length() ? clientIp : String("<unknown>"));
        log.print("; changed fields=");
        log.println(changedFields.empty() ? String("<none>") : joinFieldNames(changedFields));
    }

    /**
     * Logs a failed settings save (NVS write error) with the same format as logConfigSave().
     *
     * @param log Log sink.
     * @param route Portal route that tried to save; nullptr is logged as "<unknown>".
     * @param clientIp Requesting client address; empty is logged as "<unknown>".
     * @param changedFields Names of the fields that would have changed; empty is logged as "<none>".
     */
    inline void logConfigSaveFailure(Print &log, const char *route, const String &clientIp, const std::vector<String> &changedFields)
    {
        log.print("Config save failed via ");
        log.print(route ? route : "<unknown>");
        log.print(" from ");
        log.print(clientIp.length() ? clientIp : String("<unknown>"));
        log.print("; changed fields=");
        log.println(changedFields.empty() ? String("<none>") : joinFieldNames(changedFields));
    }
}
