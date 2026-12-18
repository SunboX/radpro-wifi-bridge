// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')
const vm = require('node:vm')
const source = fs.readFileSync(path.join(__dirname, '../../data/portal/js/radpro-update.js'), 'utf8')
const LATEST_URL = 'https://api.github.com/repos/Gissio/radpro/releases/latest'
const IMAGE_URL = 'https://raw.githubusercontent.com/Gissio/radpro-installer/0123456789abcdef0123456789abcdef01234567/bosean-fs600/firmware/radpro-bosean-fs600-en-3.2.bin'
const IDS = ['csrfToken', 'updateLocale', 'updateFile', 'updateConfirm', 'updateStart', 'updateAuto', 'updateCancel', 'updateRetry',
    'updateDownload', 'updateModel', 'updateFirmware', 'updateSupport', 'updateAvailability', 'updateProgress', 'updateStatus',
    'updateError', 'updateInstallation', 'updateScope', 'updateConfirmText', 'updateTerms', 'updateGuides', 'updateTarget',
    'updateLatestLink', 'updateLatestStatus']

/**
 * Waits for pending promise callbacks and one macrotask turn.
 * @returns {Promise<void>} Resolves on the next setImmediate() tick.
 */
const tick = () => new Promise(resolve => setImmediate(resolve))

/**
 * Builds a synthetic status reply of GET /radpro-update/status for a supported Bosean FS-600.
 * @param {Object} [overrides={}] Fields replacing the defaults.
 * @returns {Object} Status document.
 */
function status(overrides = {}) {
    const images = [
        { locale: 'de', size: 4, filename: 'radpro-bosean-fs600-de-3.2.bin', url: IMAGE_URL.replace('-en-', '-de-') },
        { locale: 'en', size: 4, filename: 'radpro-bosean-fs600-en-3.2.bin', url: IMAGE_URL }
    ]
    return { supported: true, model: 'Bosean FS-600', firmware: 'Rad Pro 3.1.1', locale: 'en', version: '3.2', busy: false,
        recoveryRequired: false, locales: images, phase: 'idle', progress: 0, uploaded: 0, expected: 0, ...overrides }
}

/**
 * Runs data/portal/js/radpro-update.js against fake DOM elements and a fake fetch that routes the bridge status,
 * the bridge POST actions, the GitHub latest-release API and the firmware download.
 * @param {Object} options Scenario.
 * @param {Object} options.state Initial status reply; replace `env.state` to change later replies.
 * @param {Object|Error} [options.release] GitHub release reply, or an Error to make the request fail.
 * @param {Uint8Array|Error} [options.image] Firmware download body, or an Error to make the download fail.
 * @returns {Promise<Object>} Environment with elements, posts, requests, mutable state and failStatus, poll(), and
 *     postReply(action, fields), which answers each bridge POST ({ ok: true } by default) and may throw to simulate a
 *     lost reply.
 */
async function load({ state, release = { tag_name: '3.2', draft: false, prerelease: false }, image = new Uint8Array([1, 2, 3, 4]) }) {
    const elements = Object.fromEntries(IDS.map(id => [id, {
        value: '', files: [], checked: false, events: {}, children: [], textContent: '',
        /**
         * Records an event handler so the test can invoke it directly.
         * @param {string} name Event type.
         * @param {Function} fn Handler.
         */
        addEventListener(name, fn) { this.events[name] = fn },
        /**
         * Appends a child option and selects it when no value is set yet, like a <select>.
         * @param {{value: string}} child Option element.
         */
        appendChild(child) {
            this.children.push(child)
            if (!this.value) {
                this.value = child.value
            }
        }
    }]))
    elements.csrfToken.value = 'csrf-test-token'
    const env = { elements, posts: [], requests: [], state, failStatus: false, poll: null, postReply: () => ({ ok: true }) }
    vm.runInNewContext(source, {
        document: { getElementById: id => elements[id], documentElement: { lang: 'en' }, createElement: () => ({}), addEventListener() {} },
        portalTranslate: (key, params = {}) => 'translated:' + key + (Object.keys(params).length ? JSON.stringify(params) : ''),
        URLSearchParams, Uint8Array, encodeURIComponent,
        btoa: value => Buffer.from(value, 'binary').toString('base64'),
        setInterval: fn => { env.poll = fn },
        /**
         * Fake fetch. Records every request with its options in `env.requests` and POST form fields in `env.posts`.
         * @param {string} url Request URL.
         * @param {{method?: string, body?: URLSearchParams}} [options={}] Request options.
         * @returns {Promise<Object>} Fake response.
         */
        fetch: async (url, options = {}) => {
            env.requests.push({ url, options })
            if (url === LATEST_URL) {
                if (release instanceof Error) {
                    throw release
                }
                return { ok: true, json: async () => release }
            }
            if (url.startsWith('https://raw.githubusercontent.com/')) {
                if (image instanceof Error) {
                    throw image
                }
                return { ok: true, arrayBuffer: async () => image.buffer }
            }
            if (!options.method) {
                if (env.failStatus) {
                    throw new Error('Offline')
                }
                return { ok: true, json: async () => env.state }
            }
            const fields = Object.fromEntries(options.body.entries())
            env.posts.push({ url, fields })
            const reply = env.postReply(url.split('/').pop(), fields)
            return { ok: reply.ok, json: async () => reply }
        }
    })
    await tick()
    return env
}

/**
 * Manual upload: a wrong file name never starts an upload, a valid file is sent as begin/chunk/start posts with the
 * CSRF token, base64 data and the catalog release as confirmation; busy, recovery, unsupported and failed-status
 * states disable or keep the right controls.
 * @returns {Promise<void>} Resolves when all checks pass.
 */
async function testManualUpload() {
    const env = await load({ state: status() })
    const { elements, posts } = env
    assert.equal(elements.updateInstallation.hidden, false)
    assert.equal(elements.updateStart.disabled, true)
    assert.equal(elements.updateAuto.disabled, true, 'Terms must be accepted before any install')
    assert.equal(elements.updateLocale.value, 'en', 'The detector firmware language is preselected')
    assert.equal(elements.updateDownload.href, IMAGE_URL)
    elements.updateFile.files = [{ name: 'wrong.bin', size: 4 }]
    elements.updateConfirm.checked = true
    elements.updateConfirm.events.change()
    await elements.updateStart.events.click()
    assert.equal(posts.length, 0, 'Wrong filename must never start a server upload')
    assert.equal(elements.updateError.textContent, 'translated:T_RADPRO_WRONG_FILE')
    elements.updateFile.files = [{ name: 'radpro-bosean-fs600-en-3.2.bin', size: 4, arrayBuffer: async () => new Uint8Array([1, 2, 3, 4]).buffer }]
    await elements.updateStart.events.click()
    assert.deepEqual(posts.map(post => post.url), ['/radpro-update/begin', '/radpro-update/chunk', '/radpro-update/start'])
    assert(posts.every(post => post.fields.csrf === 'csrf-test-token'))
    assert.equal(posts[0].fields.locale, 'en')
    assert.equal(posts[1].fields.offset, '0')
    assert.equal(posts[1].fields.data, 'AQIDBA==')
    assert.equal(posts[2].fields.confirm, '3.2', 'The confirmation names the release shown to the user')
    assert(!env.requests.some(request => request.url === IMAGE_URL), 'A manual upload never downloads')
    env.state = { ...env.state, busy: true, phase: 'writing' }
    await env.poll()
    assert.equal(elements.updateStart.disabled, true)
    assert.equal(elements.updateAuto.disabled, true)
    assert.equal(elements.updateCancel.disabled, true)
    env.state = { ...env.state, busy: false, recoveryRequired: true, uploaded: 4, expected: 4, phase: 'failed' }
    await env.poll()
    assert.equal(elements.updateRetry.hidden, false)
    assert.equal(elements.updateStart.disabled, true)
    assert.equal(elements.updateAuto.disabled, true)
    assert.equal(elements.updateCancel.disabled, true)
    assert.equal(elements.updateInstallation.hidden, false, 'Recovery controls must remain visible')
    await elements.updateRetry.events.click()
    assert.equal(posts.at(-1).url, '/radpro-update/start')
    assert.equal(posts.at(-1).fields.confirm, '3.2')
    env.state = { ...env.state, supported: false, recoveryRequired: false, locales: [] }
    await env.poll()
    assert.equal(elements.updateStart.disabled, true)
    assert.equal(elements.updateDownload.hidden, true)
    assert.equal(elements.updateInstallation.hidden, true)
    assert.equal(elements.updateScope.hidden, true)
    assert.equal(elements.updateError.hidden, true)
    assert.equal(elements.updateSupport.className, 'update-support--unsupported')
    env.state = { ...env.state, recoveryRequired: true }
    await env.poll()
    assert.equal(elements.updateInstallation.hidden, false, 'A disconnected detector must not hide active recovery')
    env.state = status()
    await env.poll()
    assert.equal(elements.updateInstallation.hidden, false)
    assert.equal(elements.updateScope.hidden, false)
    assert.equal(elements.updateSupport.className, '')
    env.failStatus = true
    await env.poll()
    assert.equal(elements.updateStart.disabled, true)
    assert.equal(elements.updateAuto.disabled, true)
    assert.equal(elements.updateError.textContent, 'Offline')
    assert.equal(elements.updateError.hidden, false)
}

/**
 * Automatic install: the browser fetches the commit-pinned image without referrer or credentials, uploads it through
 * the same begin/chunk/start flow, and confirms the catalog release. A failed download or a size mismatch sends
 * nothing to the bridge.
 * @returns {Promise<void>} Resolves when all checks pass.
 */
async function testAutomaticInstall() {
    const env = await load({ state: status() })
    const { elements, posts } = env
    await elements.updateAuto.events.click()
    assert.equal(posts.length, 0, 'Nothing starts before the terms are accepted')
    elements.updateConfirm.checked = true
    elements.updateConfirm.events.change()
    assert.equal(elements.updateAuto.disabled, false)
    assert.equal(elements.updateStart.disabled, true, 'The manual button still needs a selected file')
    await elements.updateAuto.events.click()
    const download = env.requests.find(request => request.url === IMAGE_URL)
    assert(download, 'The selected image is downloaded from its pinned URL')
    assert.equal(download.options.referrerPolicy, 'no-referrer')
    assert.equal(download.options.credentials, 'omit')
    assert.deepEqual(posts.map(post => post.url), ['/radpro-update/begin', '/radpro-update/chunk', '/radpro-update/start'])
    assert.equal(posts[0].fields.locale, 'en')
    assert.equal(posts[1].fields.data, 'AQIDBA==')
    assert.equal(posts[2].fields.confirm, '3.2')
    assert.equal(elements.updateError.textContent, '')

    elements.updateLocale.value = 'de'
    elements.updateLocale.events.change()
    posts.length = 0
    await elements.updateAuto.events.click()
    assert(env.requests.some(request => request.url === IMAGE_URL.replace('-en-', '-de-')), 'The chosen language is downloaded')
    assert.equal(posts[0].fields.locale, 'de')

    for (const [image, message] of [
        [new TypeError('Failed to fetch'), 'translated:T_RADPRO_DOWNLOAD_FAILED'],
        [new Uint8Array([1, 2, 3]), 'translated:T_RADPRO_DOWNLOAD_MISMATCH']
    ]) {
        const failing = await load({ state: status(), image })
        failing.elements.updateConfirm.checked = true
        await failing.elements.updateAuto.events.click()
        assert.equal(failing.posts.length, 0, 'A failed download must not reach the bridge')
        assert.equal(failing.elements.updateError.textContent, message)
        assert.equal(failing.elements.updateAuto.disabled, false, 'The user can retry or upload manually')
    }
}

/**
 * Failures before flashing: a chunk the bridge cannot store stops the attempt without 'start', shows the bridge
 * message and replaces the stale upload phase with the "detector not changed" hint until the next attempt. A refused
 * or unanswered 'start' never claims that, because the bridge may already be flashing.
 * @returns {Promise<void>} Resolves when all checks pass.
 */
async function testFailureBeforeFlash() {
    const writeError = 'Staging write failed at byte 0 of 4 (errno 28: No space left on device; LittleFS 0 of 2097152 bytes free).'
    const env = await load({ state: status() })
    const { elements, posts } = env
    elements.updateConfirm.checked = true
    env.postReply = (action) => {
        if (action !== 'chunk') {
            return { ok: true }
        }
        // The bridge discards the upload and keeps the message as status error.
        env.state = status({ error: writeError })
        return { ok: false, error: writeError }
    }
    await elements.updateAuto.events.click()
    assert.deepEqual(posts.map(post => post.url), ['/radpro-update/begin', '/radpro-update/chunk'], 'No start after a failed chunk')
    assert.equal(elements.updateError.textContent, writeError)
    assert.equal(elements.updateStatus.textContent, 'translated:T_RADPRO_NOT_FLASHED')
    assert.equal(elements.updateAuto.disabled, false, 'The user can try again')
    await env.poll()
    assert.equal(elements.updateStatus.textContent, 'translated:T_RADPRO_NOT_FLASHED', 'Periodic polls keep the hint')
    env.state = status({ phase: 'uploading', uploaded: 3072, expected: 4 })
    await env.poll()
    assert.equal(elements.updateStatus.textContent, 'translated:T_RADPRO_NOT_FLASHED', 'A stale upload phase is not shown as progress')

    env.state = status()
    env.postReply = () => ({ ok: true })
    await elements.updateAuto.events.click()
    assert.equal(elements.updateStatus.textContent, 'translated:T_RADPRO_PHASE_IDLE{"version":"3.2"}', 'A new attempt clears the hint')

    env.postReply = (action) => {
        if (action !== 'start') {
            return { ok: true }
        }
        env.state = status({ phase: 'staged', uploaded: 4, expected: 4 })
        return { ok: false, error: 'SHA-256 mismatch' }
    }
    await elements.updateAuto.events.click()
    assert.equal(elements.updateError.textContent, 'SHA-256 mismatch')
    assert.equal(elements.updateStatus.textContent, 'translated:T_RADPRO_PHASE_STAGED{"version":"3.2"}')

    env.postReply = (action) => {
        if (action !== 'start') {
            return { ok: true }
        }
        env.state = status({ busy: true, phase: 'connecting' })
        throw new TypeError('Failed to fetch')
    }
    await elements.updateAuto.events.click()
    assert.equal(elements.updateStatus.textContent, 'translated:T_RADPRO_PHASE_CONNECTING{"version":"3.2"}',
        'A lost start reply never claims the detector is untouched')
}

/**
 * Version display: the newest GitHub release and the installable catalog release are shown, the availability message
 * reflects the detector firmware, a newer upstream release or a newer detector firmware is explained, and a failed or
 * malformed GitHub reply is reported as unknown without blocking the install.
 * @returns {Promise<void>} Resolves when all checks pass.
 */
async function testVersionDisplay() {
    let env = await load({ state: status() })
    assert.equal(env.elements.updateTarget.textContent, '3.2')
    assert.equal(env.elements.updateLatestLink.textContent, '3.2')
    assert.equal(env.elements.updateLatestLink.href, 'https://github.com/Gissio/radpro/releases/tag/3.2')
    assert.equal(env.elements.updateLatestLink.hidden, false)
    assert.equal(env.elements.updateLatestStatus.textContent, '')
    assert.equal(env.requests.find(request => request.url === LATEST_URL).options.referrerPolicy, 'no-referrer')
    assert.equal(env.elements.updateAvailability.textContent, 'translated:T_RADPRO_UPDATE_AVAILABLE{"version":"3.2"}')
    assert.equal(env.elements.updateAvailability.hidden, false)
    assert.equal(env.elements.updateConfirmText.textContent, 'translated:T_RADPRO_CONFIRM{"version":"3.2"}')
    assert.equal(env.elements.updateScope.textContent, 'translated:T_RADPRO_SCOPE{"version":"3.2"}')
    assert.equal(env.elements.updateTerms.href, 'https://github.com/Gissio/radpro/blob/3.2/docs/legal.md')
    assert.equal(env.elements.updateGuides.href, 'https://github.com/Gissio/radpro/tree/3.2/docs/devices')
    env.state = status({ phase: 'complete' })
    await env.poll()
    assert.equal(env.elements.updateStatus.textContent, 'translated:T_RADPRO_PHASE_COMPLETE{"version":"3.2"}')

    env = await load({ state: status({ firmware: 'Rad Pro 3.2', locale: 'de' }), release: { tag_name: '3.3', draft: false, prerelease: false } })
    assert.equal(env.elements.updateLocale.value, 'de')
    assert.equal(env.elements.updateAvailability.textContent,
        'translated:T_RADPRO_UP_TO_DATE{"version":"3.2"} translated:T_RADPRO_LATEST_NEWER{"latest":"3.3","version":"3.2"}')

    env = await load({ state: status({ firmware: 'Rad Pro 3.3', supported: false }), release: { tag_name: '3.3', draft: false, prerelease: false } })
    assert.equal(env.elements.updateSupport.textContent, 'translated:T_RADPRO_INSTALLED_NEWER{"version":"3.2"}')
    assert.equal(env.elements.updateSupport.className, 'update-support--unsupported')
    assert.equal(env.elements.updateInstallation.hidden, true)

    env = await load({ state: status({ firmware: 'Rad Pro 3.1test17', supported: false }) })
    assert.equal(env.elements.updateSupport.textContent, 'translated:T_RADPRO_NOT_SUPPORTED')
    assert.equal(env.elements.updateAvailability.hidden, true)

    for (const release of [new TypeError('Failed to fetch'), { tag_name: '<img src=x>', draft: false, prerelease: false },
        { tag_name: '3.3', draft: false, prerelease: true }]) {
        env = await load({ state: status(), release })
        assert.equal(env.elements.updateLatestLink.hidden, true)
        assert.equal(env.elements.updateLatestStatus.textContent, 'translated:T_RADPRO_LATEST_UNKNOWN')
        assert.equal(env.elements.updateAvailability.textContent, 'translated:T_RADPRO_UPDATE_AVAILABLE{"version":"3.2"}')
        env.elements.updateConfirm.checked = true
        env.elements.updateConfirm.events.change()
        assert.equal(env.elements.updateAuto.disabled, false, 'A failed version check never blocks the install')
    }
}

/**
 * Runs all Rad Pro update portal scenarios.
 * @returns {Promise<void>} Resolves when all checks pass; rejects with the first assertion failure.
 */
async function main() {
    await testManualUpload()
    await testAutomaticInstall()
    await testFailureBeforeFlash()
    await testVersionDisplay()
    console.log('RadPro portal version check, automatic download, manual upload, pre-flash failure, CSRF, busy and recovery checks passed')
}
main().catch(error => { console.error(error); process.exitCode = 1 })
