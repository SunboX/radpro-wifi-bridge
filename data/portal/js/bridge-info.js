// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    // Refresh period of the bridge information table.
    const REFRESH_INTERVAL_MS = 4000

    /**
     * Reports whether the current page contains the bridge information table.
     *
     * @returns {boolean} True when #bridgeFirmware exists.
     */
    const hasBridgeInfo = () => document.getElementById('bridgeFirmware') !== null

    /**
     * Writes a value into the text content of an element, or an em dash when the value is empty.
     *
     * @param {string} id Element id; missing elements are ignored.
     * @param {*} val Value to show; null, undefined and '' render as '—'.
     * @returns {void}
     */
    const setField = (id, val) => {
        const el = document.getElementById(id)
        if (!el) {
            return
        }
        if (val === null || val === undefined || val === '') {
            el.textContent = '—'
            return
        }
        el.textContent = val
    }

    /**
     * Fetches GET /bridge.json and fills the bridge information fields. Heap values arrive in
     * bytes and are shown in kB with one decimal. Failures are logged to the console and leave
     * the previous values in place.
     *
     * @returns {Promise<void>} Resolves when the refresh finished or failed.
     */
    async function refreshBridgeInfo() {
        if (!hasBridgeInfo()) {
            return
        }
        try {
            const resp = await fetch('/bridge.json', { cache: 'no-store' })
            if (!resp.ok) {
                throw new Error('bad status')
            }
            const data = await resp.json()
            setField('chipRev', data.chipRevision)
            setField('sdkVersion', data.sdkVersion)
            setField('bridgeFirmware', data.bridgeFirmware)
            setField('heapFree', data.heapFree ? `${(data.heapFree / 1024).toFixed(1)} kB` : null)
            setField('heapMax', data.heapMax ? `${(data.heapMax / 1024).toFixed(1)} kB` : null)
            setField('wifiMode', data.wifiMode)
            setField('ipAddress', data.ipAddress)
            setField('wifiRSSI', data.wifiRSSI)
            setField('macAddress', data.macAddress)
        } catch (err) {
            console.warn('Bridge info refresh failed', err)
        }
    }

    document.addEventListener('DOMContentLoaded', () => {
        if (!hasBridgeInfo()) {
            return
        }
        refreshBridgeInfo()
        setInterval(refreshBridgeInfo, REFRESH_INTERVAL_MS)
    })
})()
