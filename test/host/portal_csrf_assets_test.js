// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')

const root = path.join(__dirname, '..', '..')

/**
 * Reads a UTF-8 text file from the repository.
 * @param {string} relPath Path relative to the repository root.
 * @returns {string} File contents.
 */
function readText(relPath) {
    return fs.readFileSync(path.join(root, relPath), 'utf8')
}

/**
 * Asserts that the form posting to `action` in a portal template contains the hidden CSRF field with the
 * {{CSRF_TOKEN}} placeholder that the firmware fills in.
 * @param {string} relPath Template path relative to the repository root.
 * @param {string} action Form action attribute to look for, for example '/mqtt'.
 * @throws {AssertionError} When the form, its bounds, or the CSRF field is missing.
 */
function assertFormHasCsrfToken(relPath, action) {
    const html = readText(relPath)
    const actionIndex = html.indexOf(`action="${action}"`)
    assert.notEqual(actionIndex, -1, `${relPath} missing form action ${action}`)
    const formStart = html.lastIndexOf('<form', actionIndex)
    const formEnd = html.indexOf('</form>', actionIndex)
    assert.notEqual(formStart, -1, `${relPath} missing form start for ${action}`)
    assert.notEqual(formEnd, -1, `${relPath} missing form end for ${action}`)
    const form = html.slice(formStart, formEnd)
    assert.match(form, /name="csrf"/, `${relPath} ${action} form missing csrf field`)
    assert.match(form, /value="\{\{CSRF_TOKEN\}\}"/, `${relPath} ${action} form missing csrf template token`)
}

/**
 * Verifies that every settings form that posts to the bridge carries the CSRF token field.
 */
function testPostFormsIncludeCsrfToken() {
    assertFormHasCsrfToken('data/portal/mqtt.html', '/mqtt')
    assertFormHasCsrfToken('data/portal/usb-recovery.html', '/usb-recovery')
    assertFormHasCsrfToken('data/portal/osem.html', '/osem')
    assertFormHasCsrfToken('data/portal/radmon.html', '/radmon')
    assertFormHasCsrfToken('data/portal/gmc.html', '/gmc')
    assertFormHasCsrfToken('data/portal/safecast.html', '/safecast')
    assertFormHasCsrfToken('data/portal/backup.html', '/backup/restore')
}

/**
 * Verifies that the OTA page embeds the CSRF token and its script sends it with the upload.
 */
function testOtaClientSendsCsrfToken() {
    const html = readText('data/portal/ota.html')
    assert.match(html, /name="csrf"/)
    assert.match(html, /value="\{\{CSRF_TOKEN\}\}"/)

    const js = readText('data/portal/js/ota-page.js')
    assert.match(js, /csrfToken/)
    assert.match(js, /csrf=/)
}

/**
 * Verifies that the menu's restart button posts to /restart with the CSRF token. The firmware answers any
 * other method with 405, so a plain GET link must not be used anywhere in the portal.
 */
function testRestartButtonPostsWithCsrfToken() {
    assertFormHasCsrfToken('data/portal/menu.html', '/restart')
    const html = readText('data/portal/menu.html')
    assert.match(html, /<form action="\/restart" method="post">/, 'menu restart form must use POST')

    const portalDir = path.join(root, 'data', 'portal')
    const pending = [portalDir]
    while (pending.length) {
        const dir = pending.pop()
        for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
            const full = path.join(dir, entry.name)
            if (entry.isDirectory()) {
                pending.push(full)
            } else if (/\.(html|js)$/.test(entry.name) && entry.name !== 'jszip.min.js') {
                const text = fs.readFileSync(full, 'utf8')
                const rel = path.relative(root, full)
                assert.doesNotMatch(text, /href=["']\/restart/, `${rel} links to /restart with GET`)
                assert.doesNotMatch(text, /action="\/restart"\s+method="get"/i, `${rel} submits /restart with GET`)
            }
        }
    }
}

testPostFormsIncludeCsrfToken()
testOtaClientSendsCsrfToken()
testRestartButtonPostsWithCsrfToken()
console.log('portal CSRF asset tests passed')
