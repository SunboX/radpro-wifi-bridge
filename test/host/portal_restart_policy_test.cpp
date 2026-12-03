// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <cassert>
#include <cstdio>

#include "ConfigPortal/PortalRestartPolicy.h"

namespace
{
using PortalRestartPolicy::Decision;
using PortalRestartPolicy::decide;

/**
 * A request that is not a POST (for example a GET from a link or an <img> tag on another site) never restarts,
 * whatever the other inputs claim, so WiFiManager's own /restart handler is never reached either.
 */
void testNonPostNeverRestarts()
{
    assert(decide(false, false, false) == Decision::RejectMethod);
    assert(decide(false, true, false) == Decision::RejectMethod);
    assert(decide(false, false, true) == Decision::RejectMethod);
    assert(decide(false, true, true) == Decision::RejectMethod);
}

/** A POST that failed the CSRF/required-field check is left to requirePortalPost()'s rejection response. */
void testRejectedPostDoesNotRestart()
{
    assert(decide(true, false, false) == Decision::RejectedPost);
    // The CSRF failure wins over the detector lock, so a forged request learns nothing about update state.
    assert(decide(true, false, true) == Decision::RejectedPost);
}

/** A valid POST keeps the 409 while a detector update must not be interrupted. */
void testDetectorUpdateBlocksValidPost()
{
    assert(decide(true, true, true) == Decision::RejectDetectorUpdate);
}

/** Only a valid POST without a blocking detector update restarts the bridge. */
void testValidPostRestarts()
{
    assert(decide(true, true, false) == Decision::Restart);
}
} // namespace

/**
 * Runs the /restart route decision tests.
 *
 * @return 0 on success; a failed assert() aborts the process.
 */
int main()
{
    testNonPostNeverRestarts();
    testRejectedPostDoesNotRestart();
    testDetectorUpdateBlocksValidPost();
    testValidPostRestarts();
    std::puts("portal restart policy tests passed");
    return 0;
}
