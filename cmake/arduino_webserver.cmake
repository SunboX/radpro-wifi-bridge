# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

# Arduino-ESP32 3.3.12 (and 2.0.17 before it) leaks memory each time a WebServer
# is destroyed. Parsing.cpp allocates the arguments of every request with new[]:
# _currentArgs holds the query arguments, _postArgs up to WEBSERVER_MAX_POST_ARGS
# form fields. It frees both only before it parses the next request, and
# WebServer::~WebServer() frees neither, so the arrays of the last request outlive
# the server. WiFiManager deletes and recreates its WebServer whenever its portal
# stops and starts, which the bridge does on every Wi-Fi outage. Each outage thus
# cost about 200 bytes of heap (more after a form was posted). Free both arrays in
# the destructor. Do not modify the shared SDK.
idf_component_get_property(arduino_target framework-arduinoespressif32 COMPONENT_LIB)
get_target_property(arduino_sources ${arduino_target} SOURCES)
get_target_property(arduino_dir ${arduino_target} SOURCE_DIR)
set(webserver_found FALSE)
foreach(source IN LISTS arduino_sources)
    get_filename_component(source_path "${source}" ABSOLUTE BASE_DIR "${arduino_dir}")
    if(source_path MATCHES "/libraries/WebServer/src/WebServer\\.cpp$")
        if(webserver_found)
            message(FATAL_ERROR "Multiple Arduino WebServer sources; review the compatibility patch")
        endif()
        set(webserver_found TRUE)
        file(READ "${source_path}" original)
        # The arrays must still be owned by the server and allocated with new[] (see Parsing.cpp).
        get_filename_component(source_dir "${source_path}" DIRECTORY)
        file(READ "${source_dir}/Parsing.cpp" parsing)
        foreach(ownership IN ITEMS
                "_currentArgs = new (std::nothrow) RequestArgument[_currentArgCount + 1]"
                "_postArgs = new (std::nothrow) RequestArgument[WEBSERVER_MAX_POST_ARGS]"
                "delete[] _currentArgs"
                "delete[] _postArgs")
            string(FIND "${parsing}" "${ownership}" found)
            if(found EQUAL -1)
                message(FATAL_ERROR "Arduino WebServer changed; review the compatibility patch")
            endif()
        endforeach()
        # The destructor must still be the reviewed version that frees neither array.
        set(destructor "WebServer::~WebServer() {\n  _server.close();\n\n  _clearRequestHeaders();\n  _clearResponseHeaders();\n  delete _chain;\n")
        string(FIND "${original}" "${destructor}" begin)
        string(FIND "${original}" "delete[] _currentArgs" already_freed)
        if(begin EQUAL -1 OR NOT already_freed EQUAL -1)
            message(FATAL_ERROR "Arduino WebServer changed; review the compatibility patch")
        endif()
        set(release [=[
  // radpro-wifi-bridge (cmake/arduino_webserver.cmake): free the argument arrays of the
  // last request. Parsing.cpp releases them only before it parses the next request.
  delete[] _currentArgs;
  _currentArgs = nullptr;
  _currentArgCount = 0;
  delete[] _postArgs;
  _postArgs = nullptr;
  _postArgsLen = 0;
]=])
        string(REPLACE "${destructor}" "${destructor}${release}" patched "${original}")
        set(destination "${CMAKE_BINARY_DIR}/framework-patches/WebServer.cpp")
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
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source_path}" "${source_dir}/Parsing.cpp")
    endif()
endforeach()
if(NOT webserver_found)
    message(FATAL_ERROR "Arduino WebServer source missing; compatibility patch was not applied")
endif()
set_property(TARGET ${arduino_target} PROPERTY SOURCES "${arduino_sources}")
