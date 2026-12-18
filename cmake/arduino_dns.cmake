# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

# Arduino-ESP32 3.3.12 resolves names with lwip_getaddrinfo() on the calling
# task. That is thread-safe, but it blocks the main loop until every DNS server
# and retry has been tried, without servicing MQTT, USB or the portal. On
# failure hostByName() returns a non-zero error code, which its callers
# (`if (!Network.hostByName(...))`) take for success and then connect to
# 0.0.0.0. Use the bridge's bounded worker instead, which returns 0 on failure.
# Do not modify the shared SDK.
idf_component_get_property(arduino_target framework-arduinoespressif32 COMPONENT_LIB)
get_target_property(arduino_sources ${arduino_target} SOURCES)
get_target_property(arduino_dir ${arduino_target} SOURCE_DIR)
set(dns_found FALSE)
foreach(source IN LISTS arduino_sources)
    get_filename_component(source_path "${source}" ABSOLUTE BASE_DIR "${arduino_dir}")
    if(source_path MATCHES "/libraries/Network/src/NetworkManager\\.cpp$")
        if(dns_found)
            message(FATAL_ERROR "Multiple Arduino DNS sources; review the compatibility patch")
        endif()
        set(dns_found TRUE)
        file(READ "${source_path}" original)
        string(FIND "${original}" "int NetworkManager::hostByName(const char *aHostname, IPAddress &aResult) {" begin)
        string(FIND "${original}" "uint8_t *NetworkManager::macAddress(uint8_t *mac) {" end)
        if(begin EQUAL -1 OR end EQUAL -1 OR NOT end GREATER begin)
            message(FATAL_ERROR "Arduino DNS changed; review the compatibility patch")
        endif()
        # The replaced body must still be the reviewed getaddrinfo() version.
        math(EXPR method_length "${end} - ${begin}")
        string(SUBSTRING "${original}" ${begin} ${method_length} method)
        string(FIND "${method}" "err = lwip_getaddrinfo(aHostname, servname, &hints, &res);" lookup)
        string(FIND "${method}" "  log_e(\"DNS Failed for '%s' with error '%d'\", aHostname, err);\n  return err;\n}" failure)
        if(lookup EQUAL -1 OR failure EQUAL -1)
            message(FATAL_ERROR "Arduino DNS changed; review the compatibility patch")
        endif()
        string(SUBSTRING "${original}" 0 ${begin} prefix)
        string(SUBSTRING "${original}" ${end} -1 suffix)
        set(replacement [=[extern "C" int radpro_resolve_hostname(const char *, uint32_t *);

int NetworkManager::hostByName(const char *hostname, IPAddress &result)
{
    result = static_cast<uint32_t>(0);
    if (!hostname || !hostname[0])
    {
        return 0;
    }
    if (result.fromString(hostname))
    {
        return 1;
    }
    uint32_t address = 0;
    const int ok = radpro_resolve_hostname(hostname, &address);
    result = address;
    if (!ok)
    {
        log_e("DNS Failed for %s", hostname);
    }
    return ok;
}

]=])
        set(patched "${prefix}${replacement}${suffix}")
        set(destination "${CMAKE_BINARY_DIR}/framework-patches/NetworkManager.cpp")
        file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/framework-patches")
        set(existing "")
        if(EXISTS "${destination}")
            file(READ "${destination}" existing)
        endif()
        if(NOT patched STREQUAL existing)
            file(WRITE "${destination}" "${patched}")
        endif()
        list(REMOVE_ITEM arduino_sources "${source}")
        list(APPEND arduino_sources "${destination}")
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source_path}")
    endif()
endforeach()
if(NOT dns_found)
    message(FATAL_ERROR "Arduino DNS source missing; compatibility patch was not applied")
endif()
set_property(TARGET ${arduino_target} PROPERTY SOURCES "${arduino_sources}")
