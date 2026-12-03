// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    // Loaded in <head> of the root portal page. A second inclusion is a no-op so the shared
    // window.portalHeadBootstrap API and its state are created exactly once.
    if (window.portalHeadBootstrap) {
        return
    }

    const CACHE_KEY = 'radproBridgeFirmwareVersion'
    const BRAND = 'RadPro WiFi Bridge'
    const PENDING_CLASS = 'portal-subtitle-pending'
    const READY_CLASS = 'portal-subtitle-ready'
    // Reveal the subtitle after this delay even if /bridge.json never answers, so the page
    // does not keep a hidden heading when the bridge is busy or the request fails.
    const FALLBACK_REVEAL_MS = 2500

    /**
     * Normalizes a firmware version string.
     *
     * @param {*} value Raw value, typically from localStorage or /bridge.json.
     * @returns {string} The trimmed version, or '' when the value is missing or not a string.
     */
    const normalizeVersion = (value) => {
        if (!value || typeof value !== 'string') {
            return ''
        }
        return value.trim()
    }

    /**
     * Reports whether the current document is the root portal page ('/').
     *
     * @returns {boolean} True when location.pathname is '/' or empty, or when no location is available.
     */
    const isRootPortalPage = () => {
        const path = (typeof location === 'object' && location && typeof location.pathname === 'string' && location.pathname) || '/'
        return path === '/' || path === ''
    }

    /**
     * Hides the subtitle until the firmware version is known by adding the pending class to
     * <html> and removing the ready class. Sets state.pending to true.
     *
     * @returns {void}
     */
    const markPending = () => {
        const root = document.documentElement
        if (root && root.classList) {
            root.classList.add(PENDING_CLASS)
            root.classList.remove(READY_CLASS)
        }
        state.pending = true
    }

    /**
     * Reveals the subtitle by swapping the pending class on <html> for the ready class.
     * Sets state.pending to false.
     *
     * @returns {void}
     */
    const markReady = () => {
        const root = document.documentElement
        if (root && root.classList) {
            root.classList.remove(PENDING_CLASS)
            root.classList.add(READY_CLASS)
        }
        state.pending = false
    }

    /**
     * Reads the firmware version cached in localStorage under CACHE_KEY.
     *
     * @returns {string} The cached version, or '' when nothing is cached or storage is unavailable.
     */
    const readCachedVersion = () => {
        try {
            return normalizeVersion(localStorage.getItem(CACHE_KEY))
        } catch (err) {
            return ''
        }
    }

    /**
     * Stores a firmware version in state.version and, best effort, in localStorage under CACHE_KEY.
     * Storage errors (private mode, quota) are ignored.
     *
     * @param {*} value Version to cache; ignored when empty or not a string.
     * @returns {string} The normalized version that was stored, or '' when nothing was stored.
     */
    const writeCachedVersion = (value) => {
        const version = normalizeVersion(value)
        if (!version) {
            return ''
        }
        state.version = version
        try {
            localStorage.setItem(CACHE_KEY, version)
        } catch (err) {}
        return version
    }

    /**
     * Writes "<BRAND> <version>" into the subtitle element, records the version in
     * element.dataset.portalSubtitleLabel for portal-locale.js, and reveals the subtitle.
     *
     * @param {HTMLElement|null} element Subtitle element, usually '.wrap > h3'.
     * @param {*} value Firmware version.
     * @returns {boolean} True when the subtitle was updated, false when the element or version is missing.
     */
    const applyVersionToSubtitle = (element, value) => {
        const version = normalizeVersion(value)
        if (!element || !version) {
            return false
        }
        element.textContent = `${BRAND} ${version}`
        if (element.dataset) {
            element.dataset.portalSubtitleLabel = version
        }
        markReady()
        return true
    }

    /**
     * Finds the portal subtitle heading ('.wrap > h3').
     *
     * @returns {Element|null} The subtitle element, or null when it is not in the DOM yet.
     */
    const findSubtitle = () => {
        if (!document || typeof document.querySelector !== 'function') {
            return null
        }
        return document.querySelector('.wrap > h3')
    }

    const state = {
        version: readCachedVersion(),
        pending: false
    }

    window.portalHeadBootstrap = {
        cacheKey: CACHE_KEY,
        state,
        readCachedVersion,
        writeCachedVersion,
        applyVersionToSubtitle,
        markPending,
        markReady
    }

    if (!isRootPortalPage()) {
        return
    }

    markPending()

    /**
     * Applies the cached version to the subtitle if both are available.
     *
     * @returns {boolean} True when the subtitle was updated.
     */
    const tryApplyKnownVersion = () => {
        const subtitle = findSubtitle()
        if (!subtitle || !state.version) {
            return false
        }
        return applyVersionToSubtitle(subtitle, state.version)
    }

    // The script runs in <head> before the body is parsed, so watch the DOM until the
    // subtitle appears and apply the cached version as soon as it does.
    let observer = null
    if (!tryApplyKnownVersion() && typeof MutationObserver === 'function' && document && document.documentElement) {
        observer = new MutationObserver(() => {
            if (tryApplyKnownVersion() && observer) {
                observer.disconnect()
                observer = null
            }
        })
        observer.observe(document.documentElement, { childList: true, subtree: true })
    }

    const fallbackTimer =
        typeof setTimeout === 'function'
            ? setTimeout(() => {
                  if (state.pending) {
                      markReady()
                  }
              }, FALLBACK_REVEAL_MS)
            : 0

    if (typeof fetch !== 'function') {
        return
    }

    // Refresh the cache from the bridge; failures keep the cached value and rely on the fallback timer.
    fetch('/bridge.json', { cache: 'no-store' })
        .then((resp) => {
            if (!resp.ok) {
                return null
            }
            return resp.json()
        })
        .then((data) => {
            const version = writeCachedVersion(data && data.bridgeFirmware)
            if (!version) {
                return
            }
            const subtitle = findSubtitle()
            if (subtitle) {
                applyVersionToSubtitle(subtitle, version)
            }
            if (observer) {
                observer.disconnect()
                observer = null
            }
            if (fallbackTimer && typeof clearTimeout === 'function') {
                clearTimeout(fallbackTimer)
            }
        })
        .catch(() => {})
})()
