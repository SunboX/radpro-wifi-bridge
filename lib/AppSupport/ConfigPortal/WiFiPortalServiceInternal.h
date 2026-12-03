/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

// Internal helpers shared by the WiFiPortalService<Area>.cpp translation units.
// Not part of the public portal API; include it only from ConfigPortal sources.

namespace WiFiPortalServiceDetail
{
/**
 * HTML injected into the <head> of every portal page: favicons, the portal icon above the page title,
 * the subtitle visibility rules, and the portal-head-bootstrap.js loader.
 *
 * Defined once in WiFiPortalService.cpp. The array has static storage duration, so its address may be
 * handed to WiFiManager::setCustomHeadElement(), which stores the pointer instead of copying the text.
 */
extern const char kPortalHeadElement[];
} // namespace WiFiPortalServiceDetail
