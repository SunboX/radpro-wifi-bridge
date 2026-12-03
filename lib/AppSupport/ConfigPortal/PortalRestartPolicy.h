/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstdint>

// Host-testable decision for the portal's /restart route (see portal_restart_policy_test.cpp).
//
// The route is registered for every HTTP method on purpose: WiFiManager 2.0.17 registers its own
// "/restart" handler (WiFiManager::handleReset(), any method, no CSRF check) right after our web server
// callback returns. Arduino-ESP32 WebServer dispatches to the first registered handler that accepts the
// method and URI, so a POST-only registration would let a plain GET fall through to WiFiManager and reboot
// the bridge. Registering for all methods and rejecting everything but a CSRF-checked POST closes that path.
namespace PortalRestartPolicy
{

/** What the /restart handler must do with the current request. */
enum class Decision : uint8_t
{
    /** Not a POST: answer 405 with "Allow: POST" and keep running. */
    RejectMethod,
    /** POST failed requirePortalPost(); that call already sent the 400/403/409 response. */
    RejectedPost,
    /** Valid POST while a detector update must not be interrupted: answer 409 and keep running. */
    RejectDetectorUpdate,
    /** Valid POST and no detector update in the way: answer 200 and reboot. */
    Restart
};

/**
 * Orders the checks for a restart request: method first, then the CSRF/required-field validation, then the
 * detector update lock. Only a request that passes all three restarts the bridge.
 *
 * @param isPost true when the request method is POST.
 * @param postAccepted Result of requirePortalPost() for this request; ignored when @p isPost is false
 *        (callers must not run the POST validation for other methods).
 * @param detectorUpdateBlocks true while RadProUpdateService::blocksBridgeUpdate() reports that the
 *        detector updater owns USB or is uploading or staging a detector image.
 * @return The action the handler must take; Decision::Restart only for an accepted POST without a
 *         blocking detector update.
 */
inline Decision decide(bool isPost, bool postAccepted, bool detectorUpdateBlocks)
{
    if (!isPost)
    {
        return Decision::RejectMethod;
    }
    if (!postAccepted)
    {
        return Decision::RejectedPost;
    }
    if (detectorUpdateBlocks)
    {
        return Decision::RejectDetectorUpdate;
    }
    return Decision::Restart;
}

} // namespace PortalRestartPolicy
