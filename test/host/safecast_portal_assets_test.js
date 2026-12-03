// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

const assert = require('node:assert/strict')
const fs = require('node:fs')
const path = require('node:path')

const root = path.join(__dirname, '..', '..')

/**
 * Reads and parses a JSON file from the repository.
 * @param {string} relPath Path relative to the repository root.
 * @returns {object} Parsed JSON value.
 */
function readJson(relPath) {
    return JSON.parse(fs.readFileSync(path.join(root, relPath), 'utf8'))
}

/**
 * Reads a UTF-8 text file from the repository.
 * @param {string} relPath Path relative to the repository root.
 * @returns {string} File contents.
 */
function readText(relPath) {
    return fs.readFileSync(path.join(root, relPath), 'utf8')
}

/**
 * Verifies that the portal menu links to the Safecast page with a translated label.
 */
function testMenuIncludesSafecastButton() {
    const html = readText('data/portal/menu.html')
    assert.match(html, /action="\/safecast"/)
    assert.match(html, /T_MENU_CONFIGURE_SAFECAST/)
}

/**
 * Verifies that the English and German locales contain the Safecast menu label and open-data warning.
 */
function testLocalesIncludeSafecastStrings() {
    const en = readJson('data/portal/locales/en.json')
    const de = readJson('data/portal/locales/de.json')

    assert.equal(en.T_MENU_CONFIGURE_SAFECAST, 'Configure Safecast')
    assert.equal(de.T_MENU_CONFIGURE_SAFECAST, 'Safecast konfigurieren')
    assert.ok(en.T_SAFECAST_OPEN_DATA_WARNING.includes('open data'))
    assert.ok(de.T_SAFECAST_OPEN_DATA_WARNING.includes('offene Datenplattform'))
}

/**
 * Verifies that the Safecast page template contains every settings field and the test and save buttons.
 */
function testSafecastTemplateContainsRequiredControls() {
    const html = readText('data/portal/safecast.html')

    assert.match(html, /name="safecastEnabled"/)
    assert.match(html, /name="safecastApiKey"/)
    assert.match(html, /name="safecastDeviceId"/)
    assert.match(html, /name="safecastLatitude"/)
    assert.match(html, /name="safecastLongitude"/)
    assert.match(html, /name="safecastHeightCm"/)
    assert.match(html, /name="safecastLocationName"/)
    assert.match(html, /name="safecastUnit"/)
    assert.match(html, /name="safecastUploadIntervalSeconds"/)
    assert.match(html, /name="safecastUseTestApi"/)
    assert.match(html, /name="safecastCustomApiBaseUrl"/)
    assert.match(html, /name="safecastDebug"/)
    assert.match(html, /value="test"/)
    assert.match(html, /value="save"/)
}

testMenuIncludesSafecastButton()
testLocalesIncludeSafecastStrings()
testSafecastTemplateContainsRequiredControls()
console.log('safecast portal asset tests passed')
