/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "ConfigPortal/WiFiPortalService.h"
#include "FileSystem/BridgeFileSystem.h"

#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <cstring>

String WiFiPortalService::htmlEscape(const String &value)
{
    String out;
    out.reserve(value.length());
    for (size_t i = 0; i < value.length(); ++i)
    {
        char c = value[i];
        switch (c)
        {
        case '&':
            out += F("&amp;");
            break;
        case '<':
            out += F("&lt;");
            break;
        case '>':
            out += F("&gt;");
            break;
        case '"':
            out += F("&quot;");
            break;
        case '\'':
            out += F("&#39;");
            break;
        default:
            out += c;
            break;
        }
    }
    return out;
}

bool WiFiPortalService::readFile(const char *path, String &out)
{
    bool fsAvailable = true;
    File file = LittleFS.open(path, "r");
    if (!file)
    {
        fsAvailable = remountLittleFsIfNeeded(path);
        if (fsAvailable)
        {
            file = LittleFS.open(path, "r");
        }
    }
    if (!file)
    {
        log_.print(F("Missing portal asset: "));
        log_.println(path);
        if (fsAvailable)
        {
            log_.print(F("LittleFS.exists? "));
            log_.println(LittleFS.exists(path) ? F("yes") : F("no"));
            dumpFilesystemContents(F("on missing asset"));
        }
        else
        {
            log_.println(F("LittleFS unavailable; cannot enumerate assets."));
        }
        return false;
    }

    log_.print(F("Serving asset: "));
    log_.print(path);
    log_.print(F(" size="));
    log_.println(file.size());

    out.clear();
    out.reserve(file.size() + 8);
    while (file.available())
    {
        out += static_cast<char>(file.read());
    }
    file.close();
    return true;
}

bool WiFiPortalService::sendStaticFile(const char *path, const char *contentType)
{
    if (!manager_.server)
    {
        return false;
    }

    File file = LittleFS.open(path, "r");
    if (!file)
    {
        if (!remountLittleFsIfNeeded(path))
        {
            return false;
        }
        file = LittleFS.open(path, "r");
    }

    if (!file)
    {
        log_.print(F("Missing portal asset: "));
        log_.println(path);
        log_.print(F("LittleFS.exists? "));
        log_.println(LittleFS.exists(path) ? F("yes") : F("no"));
        return false;
    }

    log_.print(F("Serving asset: "));
    log_.print(path);
    log_.print(F(" size="));
    log_.println(file.size());

    size_t sent = manager_.server->streamFile(file, contentType);
    file.close();

    if (sent == 0)
    {
        log_.print(F("Failed to stream asset: "));
        log_.println(path);
        return false;
    }

    log_.print(F("Served asset: "));
    log_.print(path);
    log_.print(F(" bytes="));
    log_.println(sent);
    return true;
}

void WiFiPortalService::applyTemplateReplacements(String &content, const TemplateReplacements &replacements)
{
    for (const auto &entry : replacements)
    {
        content.replace(entry.first, entry.second);
    }
}

bool WiFiPortalService::sendTemplate(const char *path, const TemplateReplacements &replacements)
{
    if (!manager_.server)
    {
        log_.print(F("Cannot send template "));
        log_.print(path);
        log_.println(F(": web server not ready."));
        return false;
    }

    String content;
    if (!readFile(path, content))
    {
        log_.print(F("Retrying template load: "));
        log_.println(path);
        // Attempt to reload the menu snippet in case LittleFS mounted late.
        if (strcmp(path, "/portal/menu.html") == 0)
        {
            menuHtml_ = String();
            ensureMenuHtmlLoaded();
            content = menuHtml_;
        }

        if (!content.length())
        {
            sendTemplateError(path);
            return false;
        }
    }

    applyTemplateReplacements(content, replacements);

    manager_.server->send(200, "text/html", content);
    log_.print(F("Served template OK: "));
    log_.println(path);
    return true;
}

void WiFiPortalService::sendTemplateError(const char *path)
{
    if (!manager_.server)
    {
        log_.print(F("Cannot send template error for "));
        log_.print(path);
        log_.println(F(" because server is null."));
        return;
    }
    String body = String(F("Template not found: ")) + path;
    manager_.server->send(500, "text/plain", body);
    log_.print(F("Sent template error response for "));
    log_.println(path);
}

String WiFiPortalService::resolvePortalLocale() const
{
    DeviceInfoSnapshot snap = deviceInfo_.snapshot();
    String locale = snap.locale;
    locale.trim();
    locale.toLowerCase();
    if (locale.startsWith("de"))
    {
        return "de";
    }
    return "en";
}

void WiFiPortalService::appendCommonTemplateVars(TemplateReplacements &replacements)
{
    ensureCsrfToken();
    String locale = resolvePortalLocale();
    replacements.emplace_back("{{LOCALE}}", locale);
    replacements.emplace_back("{{CSRF_TOKEN}}", csrfToken_);
}

bool WiFiPortalService::remountLittleFsIfNeeded(const char *context)
{
    log_.print(F("LittleFS unavailable while accessing "));
    log_.print(context);
    log_.println(F("; attempting remount."));
    if (LittleFS.begin(false, BridgeFileSystem::kBasePath, BridgeFileSystem::kMaxFiles, BridgeFileSystem::kLabel))
    {
        log_.println(F("LittleFS remount successful."));
        dumpFilesystemContents(F("after remount"));
        return true;
    }
    log_.println(F("LittleFS remount failed."));
    return false;
}

void WiFiPortalService::dumpFilesystemContents(const __FlashStringHelper *reason)
{
    BridgeFileSystem::dumpTree(log_, reason);
}

void WiFiPortalService::ensureMenuHtmlLoaded()
{
    log_.println(F("ensureMenuHtmlLoaded(): checking cached menu HTML…"));
    if (menuHtml_.length())
    {
        log_.println(F("Menu HTML already loaded."));
        return;
    }
    log_.print(F("ensureMenuHtmlLoaded(): loading /portal/menu.html (exists? "));
    log_.print(LittleFS.exists("/portal/menu.html") ? F("yes") : F("no"));
    log_.println(F(")"));
    if (!readFile("/portal/menu.html", menuHtml_))
    {
        log_.println(F("Failed to load /portal/menu.html"));
    }
    else
    {
        log_.print(F("Loaded menu HTML ("));
        log_.print(menuHtml_.length());
        log_.println(F(" bytes)."));
        if (paramsAttached_)
        {
            log_.println(F("Re-applying custom menu HTML to WiFiManager."));
            applyMenuHtmlForLocale(resolvePortalLocale());
        }
    }
}

void WiFiPortalService::applyMenuHtmlForLocale(const String &locale)
{
    if (!menuHtml_.length())
    {
        return;
    }

    if (menuHtmlLocale_ == locale && menuHtmlRendered_.length())
    {
        manager_.setCustomMenuHTML(menuHtmlRendered_.c_str());
        return;
    }

    menuHtmlRendered_ = menuHtml_;
    menuHtmlRendered_.replace("{{PORTAL_LOCALE}}", locale);
    // The restart button posts this token. Caching it with the locale is safe because the token is created
    // once (ensureCsrfToken() runs first) and stays the same until the next reboot.
    ensureCsrfToken();
    menuHtmlRendered_.replace("{{CSRF_TOKEN}}", csrfToken_);
    menuHtmlLocale_ = locale;

    // WiFiManager stores this pointer; menuHtmlRendered_ must not change until the next call.
    manager_.setCustomMenuHTML(menuHtmlRendered_.c_str());
}
