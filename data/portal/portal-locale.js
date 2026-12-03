// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    // Pages may include this loader more than once (WiFiManager chrome plus page template).
    // Later inclusions only re-apply translations to the current DOM.
    if (window.portalLocaleLoaderInitialized) {
        if (typeof window.portalApplyTranslations === 'function') {
            window.portalApplyTranslations()
        }
        return
    }
    window.portalLocaleLoaderInitialized = true

    const supportedLocales = ['en', 'de']

    /**
     * Maps a locale tag to one of the supported portal locales.
     *
     * @param {*} value Locale tag such as 'de', 'de-DE' or 'EN'.
     * @param {?string} [fallback='en'] Value returned when the tag is empty or unsupported; may be null.
     * @returns {?string} 'en', 'de', or the fallback.
     */
    const normalizeLocale = (value, fallback = 'en') => {
        if (!value || typeof value !== 'string') {
            return fallback
        }
        const cleaned = value.trim().toLowerCase()
        if (!cleaned) {
            return fallback
        }
        for (const locale of supportedLocales) {
            if (cleaned === locale || cleaned.startsWith(locale + '-')) {
                return locale
            }
        }
        return fallback
    }

    const localeMarker = document.querySelector('[data-portal-locale-marker="true"]')
    const portalHeadBootstrap = window.portalHeadBootstrap || null
    // Precedence: explicit window override, <body data-portal-locale-value>, marker element, <html lang>.
    const requestedLocale = normalizeLocale(
        (typeof window.portalPreferredLocale === 'string' && window.portalPreferredLocale) ||
            (document.body && document.body.getAttribute('data-portal-locale-value')) ||
            (localeMarker && localeMarker.getAttribute('data-portal-locale-value')) ||
            document.documentElement.getAttribute('lang'),
        'en'
    )
    const state = {
        locale: 'en',
        fallback: {},
        active: {},
        bridgeFirmware: readInitialBridgeFirmware()
    }

    /**
     * Normalizes a subtitle label (firmware version or IP address).
     *
     * @param {*} value Raw label.
     * @returns {string} The trimmed label, or '' when it is missing or not a string.
     */
    function normalizeSubtitleLabel(value) {
        if (!value || typeof value !== 'string') {
            return ''
        }
        return value.trim()
    }

    /**
     * Reads the firmware version cached by portal-head-bootstrap.js, if that script ran.
     *
     * @returns {string} The cached version, or '' when unknown.
     */
    function readInitialBridgeFirmware() {
        if (!portalHeadBootstrap) {
            return ''
        }
        if (typeof portalHeadBootstrap.readCachedVersion === 'function') {
            return normalizeSubtitleLabel(portalHeadBootstrap.readCachedVersion())
        }
        return normalizeSubtitleLabel(portalHeadBootstrap.state && portalHeadBootstrap.state.version)
    }

    /**
     * Stores the firmware version in the portal-head-bootstrap.js cache when that API exists.
     *
     * @param {*} version Firmware version from /bridge.json.
     * @returns {string} The normalized version, or '' when the version is empty.
     */
    function writeBridgeFirmwareCache(version) {
        const normalized = normalizeSubtitleLabel(version)
        if (!normalized || !portalHeadBootstrap || typeof portalHeadBootstrap.writeCachedVersion !== 'function') {
            return normalized
        }
        return normalizeSubtitleLabel(portalHeadBootstrap.writeCachedVersion(normalized))
    }

    /**
     * Reports whether the subtitle is still hidden while the firmware version loads.
     *
     * @returns {boolean} True when the bootstrap state or the 'portal-subtitle-pending' class on <html> says so.
     */
    function isPortalSubtitlePending() {
        if (portalHeadBootstrap && portalHeadBootstrap.state && portalHeadBootstrap.state.pending) {
            return true
        }
        return !!(
            document.documentElement &&
            document.documentElement.classList &&
            document.documentElement.classList.contains('portal-subtitle-pending')
        )
    }

    /**
     * Reveals the subtitle, through portal-head-bootstrap.js when available, otherwise by
     * swapping the pending class on <html> for 'portal-subtitle-ready'.
     *
     * @returns {void}
     */
    function markPortalSubtitleReady() {
        if (portalHeadBootstrap && typeof portalHeadBootstrap.markReady === 'function') {
            portalHeadBootstrap.markReady()
            return
        }
        if (!document.documentElement || !document.documentElement.classList) {
            return
        }
        document.documentElement.classList.remove('portal-subtitle-pending')
        document.documentElement.classList.add('portal-subtitle-ready')
    }

    const portalLocaleChrome = {
        /**
         * Extracts the label after the "RadPro WiFi Bridge" brand from a subtitle text, for
         * example the version or IP address WiFiManager rendered.
         *
         * @param {*} text Current subtitle text.
         * @returns {string} The label, or '' when the text has no brand prefix or only the generic heading.
         */
        extractPortalSubtitleLabel(text) {
            const trimmed = normalizeSubtitleLabel(text)
            if (!trimmed || !trimmed.startsWith('RadPro WiFi Bridge')) {
                return ''
            }

            let label = trimmed.slice('RadPro WiFi Bridge'.length).trim()
            if (!label) {
                return ''
            }
            if (label.startsWith('-')) {
                label = label.slice(1).trim()
            }
            if (!label || label === 'Configuration' || label === 'Konfiguration') {
                return ''
            }
            return label
        },

        /**
         * Builds the translated subtitle from T_PORTAL_SUBTITLE.
         *
         * @param {function(string, Object): string} translate Translation function, normally portalTranslate.
         * @param {*} label Version or IP address; substituted for both {version} and {ip}.
         * @returns {string} The translated subtitle, or '' when the label or translator is missing.
         */
        buildPortalSubtitle(translate, label) {
            const normalized = normalizeSubtitleLabel(label)
            if (!normalized || typeof translate !== 'function') {
                return ''
            }
            return translate('T_PORTAL_SUBTITLE', { version: normalized, ip: normalized })
        },

        /**
         * Rewrites a subtitle element with the translated subtitle and remembers the label in
         * element.dataset.portalSubtitleLabel. The label comes from, in order: version, the
         * stored dataset label, or (unless disabled) the label already shown in the element.
         *
         * @param {HTMLElement|null} element Subtitle element.
         * @param {function(string, Object): string} translate Translation function.
         * @param {*} version Preferred label, usually the bridge firmware version.
         * @param {{allowExistingLabel: (boolean|undefined)}} [options={}] Set allowExistingLabel to false to ignore the current text.
         * @returns {string} The translated subtitle that was applied, or '' when nothing changed.
         */
        applyPortalSubtitle(element, translate, version, options = {}) {
            if (!element) {
                return ''
            }

            const dataset = element.dataset || {}
            const allowExistingLabel = options.allowExistingLabel !== false
            const label =
                normalizeSubtitleLabel(version) ||
                normalizeSubtitleLabel(dataset.portalSubtitleLabel) ||
                (allowExistingLabel ? this.extractPortalSubtitleLabel(element.textContent) : '')
            if (!label) {
                return ''
            }

            dataset.portalSubtitleLabel = label
            const translated = this.buildPortalSubtitle(translate, label)
            if (translated) {
                element.textContent = translated
            }
            return translated
        }
    }

    window.portalLocaleChrome = portalLocaleChrome

    /**
     * Looks up a translation in the active locale, then the English fallback, and replaces
     * every {token} placeholder with the matching parameter.
     *
     * @param {string} key Translation key, for example 'T_PORTAL_HEADING'.
     * @param {Object<string, *>} [params={}] Placeholder values.
     * @returns {string} The translated text, or the key itself when no translation is loaded.
     */
    window.portalTranslate = function translate(key, params = {}) {
        let text = state.active[key] || state.fallback[key] || key
        for (const [token, value] of Object.entries(params)) {
            const pattern = new RegExp(`\\{${token}\\}`, 'g')
            text = text.replace(pattern, value)
        }
        return text
    }

    window.portalApplyTranslations = applyTranslations

    // Load English first as the fallback dictionary, then the requested locale or, when the
    // page requested English, the locale reported by the detector in /device.json.
    document.addEventListener('DOMContentLoaded', () => {
        loadLocale('en', true)
            .then(() => {
                if (requestedLocale !== 'en') {
                    return loadLocale(requestedLocale, false)
                }
                return detectDeviceLocale().then((detected) => {
                    if (detected && detected !== 'en') {
                        return loadLocale(detected, false)
                    }
                    return null
                })
            })
            .catch((err) => {
                console.warn('Localization load failed', err)
            })
            .finally(() => {
                if (!Object.keys(state.active).length) {
                    state.active = state.fallback
                }
                applyTranslations()
                loadBridgeFirmwareVersion()
            })
    })

    /**
     * Fetches GET /portal/locales/<locale>.json and installs it as the fallback or active dictionary.
     * Errors are logged; a failed non-English load falls back to the English dictionary.
     *
     * @param {string} locale Locale tag; normalized to a supported locale.
     * @param {boolean} isFallback True to load the English fallback dictionary.
     * @returns {Promise<void>} Resolves after the dictionary was installed or the load failed; never rejects.
     */
    function loadLocale(locale, isFallback) {
        locale = normalizeLocale(locale, 'en')
        return fetch(`/portal/locales/${locale}.json`, { cache: 'no-store' })
            .then((resp) => {
                if (!resp.ok) {
                    throw new Error(`HTTP ${resp.status}`)
                }
                return resp.json()
            })
            .then((dict) => {
                if (isFallback) {
                    state.fallback = dict
                    if (!Object.keys(state.active).length) {
                        state.active = dict
                        state.locale = locale
                    }
                } else {
                    state.active = dict
                    state.locale = locale
                }
            })
            .catch((err) => {
                console.warn('Failed to load locale', locale, err)
                if (!isFallback && locale !== 'en') {
                    state.active = state.fallback
                }
            })
    }

    /**
     * Reads the detector locale from GET /device.json.
     *
     * @returns {Promise<?string>} A supported locale, or null when unknown, unsupported or the request failed.
     */
    function detectDeviceLocale() {
        return fetch('/device.json', { cache: 'no-store' })
            .then((resp) => {
                if (!resp.ok) {
                    return null
                }
                return resp.json()
            })
            .then((data) => {
                if (!data || typeof data.locale !== 'string') {
                    return null
                }
                return normalizeLocale(data.locale, null)
            })
            .catch(() => null)
    }

    // English text nodes rendered by WiFiManager itself, which carries no data-i18n attributes.
    const WIFI_MANAGER_TEXT_PATTERNS = [
        {
            regex: /^RadPro WiFi Bridge Configuration$/,
            key: 'T_PORTAL_HEADING'
        },
        {
            regex: /^Configure WiFi$/,
            key: 'T_PORTAL_WIFI_BUTTON'
        },
        {
            regex: /^Connected to (.+)$/,
            key: 'T_PORTAL_CONNECTED',
            /**
             * @param {RegExpExecArray} match Match of the pattern regex.
             * @returns {{ssid: string}} Translation parameters.
             */
            params: (match) => ({ ssid: match[1] })
        },
        {
            regex: /^with IP (.+)$/,
            key: 'T_PORTAL_IP',
            /**
             * @param {RegExpExecArray} match Match of the pattern regex.
             * @returns {{ip: string}} Translation parameters.
             */
            params: (match) => ({ ip: match[1] })
        }
    ]

    /**
     * Applies the loaded translations to the DOM: [data-i18n] text, [data-i18n-html] markup,
     * the document title from <body data-i18n-title>, WiFiManager chrome and the subtitle.
     * The original content is kept in data-i18n-default. Dispatches 'portal-locale-ready'
     * with detail.locale afterwards.
     *
     * @returns {void}
     */
    function applyTranslations() {
        document.querySelectorAll('[data-i18n]').forEach((el) => {
            if (!el.dataset.i18nDefault) {
                el.dataset.i18nDefault = el.textContent
            }
            const key = el.getAttribute('data-i18n')
            const text = portalTranslate(key)
            if (text) {
                el.textContent = text
            }
        })

        document.querySelectorAll('[data-i18n-html]').forEach((el) => {
            if (!el.dataset.i18nDefault) {
                el.dataset.i18nDefault = el.innerHTML
            }
            const key = el.getAttribute('data-i18n-html')
            const text = portalTranslate(key)
            if (text) {
                el.innerHTML = text
            }
        })

        if (document.body && document.body.dataset.i18nTitle) {
            document.title = portalTranslate(document.body.dataset.i18nTitle)
        }

        translateWifiManagerChrome()
        refreshPortalSubtitle(state.bridgeFirmware, { allowExistingLabel: !isPortalSubtitlePending() })
        document.dispatchEvent(
            new CustomEvent('portal-locale-ready', {
                detail: { locale: state.locale }
            })
        )
    }

    /**
     * Finds the subtitle heading ('.wrap h3') that carries the brand label or a stored label.
     *
     * @returns {Element|null} The subtitle element, or null when the page has none.
     */
    function findPortalSubtitleElement() {
        const wrap = document.querySelector('.wrap')
        if (!wrap || typeof wrap.querySelector !== 'function') {
            return null
        }
        const subtitle = wrap.querySelector('h3')
        if (!subtitle) {
            return null
        }
        if (
            !portalLocaleChrome.extractPortalSubtitleLabel(subtitle.textContent) &&
            !(subtitle.dataset && subtitle.dataset.portalSubtitleLabel)
        ) {
            return null
        }
        return subtitle
    }

    /**
     * Re-renders the translated subtitle and reveals it when it was updated.
     *
     * @param {*} version Preferred label, usually the bridge firmware version.
     * @param {{allowExistingLabel: (boolean|undefined)}} [options={}] Passed to applyPortalSubtitle().
     * @returns {string} The applied subtitle, or '' when nothing changed.
     */
    function refreshPortalSubtitle(version, options = {}) {
        const subtitle = findPortalSubtitleElement()
        if (!subtitle) {
            return ''
        }
        const translated = portalLocaleChrome.applyPortalSubtitle(subtitle, portalTranslate, version, options)
        if (translated) {
            markPortalSubtitleReady()
        }
        return translated
    }

    /**
     * Fetches GET /bridge.json, caches bridgeFirmware and shows it in the subtitle. Skipped when
     * the page has no subtitle.
     *
     * @returns {Promise<?string>} The firmware version, or null when unavailable; never rejects.
     */
    function loadBridgeFirmwareVersion() {
        if (!findPortalSubtitleElement()) {
            return Promise.resolve(null)
        }

        return fetch('/bridge.json', { cache: 'no-store' })
            .then((resp) => {
                if (!resp.ok) {
                    return null
                }
                return resp.json()
            })
            .then((data) => {
                const version = writeBridgeFirmwareCache(data && data.bridgeFirmware)
                if (!version) {
                    return null
                }
                state.bridgeFirmware = version
                refreshPortalSubtitle(version, { allowExistingLabel: false })
                return version
            })
            .catch((err) => {
                console.warn('Bridge firmware lookup failed', err)
                return null
            })
    }

    /**
     * Translates English text nodes rendered by WiFiManager (WIFI_MANAGER_TEXT_PATTERNS) in
     * place, keeping surrounding whitespace, and rewrites the "<strong>Connected</strong> to
     * <ssid>" status message in .msg blocks.
     *
     * @returns {void}
     */
    function translateWifiManagerChrome() {
        const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT, null)
        const candidates = []
        let node
        while ((node = walker.nextNode())) {
            if (!node.nodeValue) {
                continue
            }
            const trimmed = node.nodeValue.trim()
            if (!trimmed) {
                continue
            }
            candidates.push({ node, original: node.nodeValue, trimmed })
        }

        candidates.forEach(({ node, original, trimmed }) => {
            for (const pattern of WIFI_MANAGER_TEXT_PATTERNS) {
                const match = pattern.regex.exec(trimmed)
                if (!match) {
                    continue
                }
                const params = pattern.params ? pattern.params(match) : {}
                const replacement = portalTranslate(pattern.key, params)
                if (!replacement) {
                    break
                }
                const start = original.indexOf(trimmed)
                const leading = start >= 0 ? original.slice(0, start) : ''
                const trailing = start >= 0 ? original.slice(start + trimmed.length) : ''
                node.nodeValue = leading + replacement + trailing
                break
            }
        })

        document.querySelectorAll('.msg strong').forEach((el) => {
            const tail = el.nextSibling
            if (!tail || tail.nodeType !== Node.TEXT_NODE) {
                return
            }
            const match = tail.textContent.match(/^\s*to\s+(.*)$/i)
            if (!match) {
                return
            }
            const ssid = match[1]
            const translated = portalTranslate('T_PORTAL_CONNECTED', { ssid })
            if (translated && translated !== 'T_PORTAL_CONNECTED') {
                el.textContent = translated
                tail.textContent = ''
            }
        })
    }
})()
