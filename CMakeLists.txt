# SPDX-FileCopyrightText: 2026 André Fiedler
# SPDX-License-Identifier: GPL-3.0-or-later

# ESP-IDF project entry point. The included cmake/ scripts compile patched copies of
# framework sources inside this build without modifying the shared framework packages.

cmake_minimum_required(VERSION 3.16.0)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(radpro-wifi-bridge)

include(cmake/arduino_wifi_client.cmake)
include(cmake/arduino_dns.cmake)
include(cmake/arduino_http_headers.cmake)
include(cmake/esp_idf_usb_hub.cmake)

include(cmake/esp_idf_panic_capture.cmake)
