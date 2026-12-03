// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const vm = require('node:vm')

/**
 * Runs data/portal/portal-locale.js in a VM sandbox with a minimal fake document; fetch rejects and timers
 * never fire.
 * @param {object|null} [bootstrap=null] Value exposed as `window.portalHeadBootstrap`, or null when the head bootstrap is absent.
 * @returns {object} The `window.portalLocaleChrome` helpers the script exports.
 */
function loadPortalLocaleChrome(bootstrap = null) {
    const scriptPath = path.join(__dirname, '..', '..', 'data', 'portal', 'portal-locale.js')
    const source = fs.readFileSync(scriptPath, 'utf8')
    const sandbox = {
        console,
        fetch: () => Promise.reject(new Error('fetch not expected in unit test')),
        setTimeout: () => 0,
        clearTimeout: () => {},
        CustomEvent: class CustomEvent {
            /**
             * Minimal `CustomEvent` stand-in.
             * @param {string} name Event type.
             * @param {{detail: *}} [init={}] Event options; only `detail` is kept.
             */
            constructor(name, init = {}) {
                this.type = name
                this.detail = init.detail
            }
        },
        NodeFilter: { SHOW_TEXT: 4 }
    }

    sandbox.window = sandbox
    sandbox.portalHeadBootstrap = bootstrap
    sandbox.document = {
        body: {
            dataset: {},
            getAttribute: () => 'en'
        },
        documentElement: {
            getAttribute: () => 'en'
        },
        querySelector: () => null,
        querySelectorAll: () => [],
        addEventListener: () => {},
        dispatchEvent: () => {}
    }

    vm.createContext(sandbox)
    vm.runInContext(source, sandbox, { filename: 'portal-locale.js' })
    return sandbox.window.portalLocaleChrome
}

/**
 * Fake `portalTranslate()` that knows only the subtitle key.
 * @param {string} key Translation key.
 * @param {{version: string}} [params={}] Placeholder values.
 * @returns {string} The English subtitle with `params.version` for T_PORTAL_SUBTITLE, otherwise the key itself.
 */
function translate(key, params = {}) {
    if (key !== 'T_PORTAL_SUBTITLE') {
        return key
    }
    return `RadPro WiFi Bridge ${params.version}`
}

/**
 * Verifies that a known firmware version replaces the "- <IP>" suffix of the header subtitle.
 */
function testReplacesDashSeparatedIpWithVersion() {
    const chrome = loadPortalLocaleChrome()
    assert.ok(chrome, 'expected portal subtitle helpers to be exposed')

    const subtitle = {
        textContent: 'RadPro WiFi Bridge - 192.168.1.59',
        dataset: {}
    }

    const text = chrome.applyPortalSubtitle(subtitle, translate, '1.15.6')
    assert.equal(text, 'RadPro WiFi Bridge 1.15.6')
    assert.equal(subtitle.textContent, 'RadPro WiFi Bridge 1.15.6')
    assert.equal(subtitle.dataset.portalSubtitleLabel, '1.15.6')
}

/**
 * Verifies that without a version the subtitle keeps the existing IP label, minus the dash separator.
 */
function testFallsBackToExistingLabelWhenVersionMissing() {
    const chrome = loadPortalLocaleChrome()
    const subtitle = {
        textContent: 'RadPro WiFi Bridge - 192.168.1.59',
        dataset: {}
    }

    const text = chrome.applyPortalSubtitle(subtitle, translate, '')
    assert.equal(text, 'RadPro WiFi Bridge 192.168.1.59')
    assert.equal(subtitle.textContent, 'RadPro WiFi Bridge 192.168.1.59')
    assert.equal(subtitle.dataset.portalSubtitleLabel, '192.168.1.59')
}

/**
 * Verifies that `allowExistingLabel: false` leaves the subtitle untouched while the version is still unknown.
 */
function testCanSkipExistingIpFallbackWhileBootstrapPending() {
    const chrome = loadPortalLocaleChrome()
    const subtitle = {
        textContent: 'RadPro WiFi Bridge - 192.168.1.59',
        dataset: {}
    }

    const text = chrome.applyPortalSubtitle(subtitle, translate, '', { allowExistingLabel: false })
    assert.equal(text, '')
    assert.equal(subtitle.textContent, 'RadPro WiFi Bridge - 192.168.1.59')
    assert.equal(subtitle.dataset.portalSubtitleLabel, undefined)
}

testReplacesDashSeparatedIpWithVersion()
testFallsBackToExistingLabelWhenVersionMissing()
testCanSkipExistingIpFallbackWhileBootstrapPending()
// The main menu loads the header bootstrap before this script. Its cached version
// must be readable during state initialization, before helper assignments run.
assert.ok(loadPortalLocaleChrome({ readCachedVersion: () => '1.15.14' }))
assert.ok(loadPortalLocaleChrome({ state: { version: '1.15.14' } }))
console.log('portal locale subtitle tests passed')
