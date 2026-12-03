// SPDX-FileCopyrightText: 2026 André Fiedler
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "Arduino.h"

/** Host stand-in for the Arduino-ESP32 `WebServer`. Records the last response instead of sending it. */
class WebServer
{
public:
    /**
     * Stands in for `WebServer::send(code, contentType, content)` and stores its arguments in the public
     * members below. Later calls overwrite earlier responses.
     * @param status HTTP status code.
     * @param contentType MIME type; must not be null.
     * @param body Response body.
     */
    void send(int status, const char *contentType, const String &body)
    {
        status_ = status;
        contentType_ = contentType;
        body_ = body;
    }

    /** Status code of the last send(), 0 before any response. */
    int status_ = 0;
    /** Content type of the last send(). */
    String contentType_;
    /** Body of the last send(). */
    String body_;
};

/**
 * Host stand-in for the tzapu `WiFiManager`, reduced to the web server the portal code responds through.
 *
 * The real member is a `std::unique_ptr<WM_WebServer>`; this shim uses a non-owning raw pointer.
 */
struct WiFiManager
{
    /** Server that handlers respond through; tests point it at a WebServer they inspect. */
    WebServer *server = nullptr;
};
