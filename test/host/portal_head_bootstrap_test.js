// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const vm = require('node:vm')

/**
 * Runs data/portal/portal-head-bootstrap.js in a VM sandbox with fake localStorage, document, and
 * MutationObserver objects.
 * @param {Object<string, string>} [localStorageValues={}] Initial localStorage contents; setItem() writes back into this object.
 * @returns {object} The `window.portalHeadBootstrap` API the script exports.
 */
function loadPortalHeadBootstrap(localStorageValues = {}) {
    const scriptPath = path.join(__dirname, '..', '..', 'data', 'portal', 'portal-head-bootstrap.js')
    const source = fs.readFileSync(scriptPath, 'utf8')

    const localStorage = {
        /**
         * Fake `localStorage.getItem()`.
         * @param {string} key Storage key.
         * @returns {string|null} Stored value, or null when the key is missing.
         */
        getItem(key) {
            return Object.prototype.hasOwnProperty.call(localStorageValues, key) ? localStorageValues[key] : null
        },
        /**
         * Fake `localStorage.setItem()`.
         * @param {string} key Storage key.
         * @param {*} value Value stored as a string.
         */
        setItem(key, value) {
            localStorageValues[key] = String(value)
        }
    }

    const documentElement = {
        classList: {
            added: [],
            removed: [],
            /**
             * Records a class added to the root element.
             * @param {string} name Class name.
             */
            add(name) {
                this.added.push(name)
            },
            /**
             * Records a class removed from the root element.
             * @param {string} name Class name.
             */
            remove(name) {
                this.removed.push(name)
            }
        }
    }

    const sandbox = {
        console,
        localStorage,
        location: { pathname: '/' },
        document: {
            documentElement,
            querySelector: () => null
        },
        MutationObserver: class MutationObserver {
            /**
             * Stores the observer callback without ever invoking it.
             * @param {Function} cb Mutation callback.
             */
            constructor(cb) {
                this.cb = cb
            }
            /** Ignores observation requests. */
            observe() {}
            /** Ignores disconnect requests. */
            disconnect() {}
        }
    }

    sandbox.window = sandbox
    vm.createContext(sandbox)
    vm.runInContext(source, sandbox, { filename: 'portal-head-bootstrap.js' })
    return sandbox.window.portalHeadBootstrap
}

/**
 * Verifies that applyVersionToSubtitle() replaces the IP address in the header subtitle with the firmware version.
 */
function testUsesCachedVersionToReplaceIpSubtitle() {
    const bootstrap = loadPortalHeadBootstrap({
        [loadPortalHeadBootstrap().cacheKey]: '1.15.6'
    })
    const subtitle = {
        textContent: 'RadPro WiFi Bridge - 192.168.1.59',
        dataset: {}
    }

    const changed = bootstrap.applyVersionToSubtitle(subtitle, '1.15.6')
    assert.equal(changed, true)
    assert.equal(subtitle.textContent, 'RadPro WiFi Bridge 1.15.6')
    assert.equal(subtitle.dataset.portalSubtitleLabel, '1.15.6')
}

/**
 * Verifies that readCachedVersion() returns the firmware version cached in localStorage.
 */
function testReadsCachedVersionFromLocalStorage() {
    const bootstrap = loadPortalHeadBootstrap({
        radproBridgeFirmwareVersion: '1.15.6'
    })
    assert.equal(bootstrap.readCachedVersion(), '1.15.6')
}

testUsesCachedVersionToReplaceIpSubtitle()
testReadsCachedVersionFromLocalStorage()
console.log('portal head bootstrap tests passed')
