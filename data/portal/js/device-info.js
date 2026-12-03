// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    // Refresh period of the detector information table.
    const REFRESH_INTERVAL_MS = 10000

    /**
     * Reports whether the current page contains the detector information table.
     *
     * @returns {boolean} True when #deviceId exists.
     */
    const hasDeviceInfo = () => document.getElementById('deviceId') !== null

    /**
     * Writes a value, optionally followed by a unit, into the text content of an element.
     *
     * @param {string} id Element id; missing elements are ignored.
     * @param {*} val Value to show; null, undefined and '' render as '—'.
     * @param {string} [unit=''] Optional unit appended after a space.
     * @returns {void}
     */
    const setField = (id, val, unit = '') => {
        const el = document.getElementById(id)
        if (!el) {
            return
        }
        if (val === null || val === undefined || val === '') {
            el.textContent = '—'
            return
        }
        el.textContent = unit ? `${val} ${unit}`.trim() : val
    }

    // Age of the last measurement in seconds as a string with one decimal, or null when unknown.
    let lastMeasurementSeconds = null

    /**
     * Renders #measurementAge from lastMeasurementSeconds using the T_MEASUREMENT_AGE translation.
     * Shows '—' when the age is unknown or the translation is not loaded yet. Also runs on
     * 'portal-locale-ready' so the text follows a locale change.
     *
     * @returns {void}
     */
    const updateMeasurementAgeDisplay = () => {
        if (!hasDeviceInfo()) {
            return
        }
        if (lastMeasurementSeconds === null) {
            setField('measurementAge', '—')
            return
        }
        const translated =
            typeof portalTranslate === 'function' ? portalTranslate('T_MEASUREMENT_AGE', { seconds: lastMeasurementSeconds }) : null
        if (!translated || translated === 'T_MEASUREMENT_AGE') {
            setField('measurementAge', '—')
        } else {
            setField('measurementAge', translated)
        }
    }

    /**
     * Fetches GET /device.json and fills the detector information fields. devicePower '1'/'0'
     * is shown as the translated on/off label; measurementAgeMs (milliseconds) is converted to
     * seconds. Failures are logged to the console and leave the previous values in place.
     *
     * @returns {Promise<void>} Resolves when the refresh finished or failed.
     */
    async function refreshDeviceInfo() {
        if (!hasDeviceInfo()) {
            return
        }
        try {
            const resp = await fetch('/device.json', { cache: 'no-store' })
            if (!resp.ok) {
                throw new Error('bad status')
            }
            const data = await resp.json()
            setField('manufacturer', data.manufacturer)
            setField('model', data.model)
            setField('firmware', data.firmware)
            setField('deviceId', data.deviceId)
            setField('locale', data.locale)
            const powerLabel =
                data.devicePower === '1'
                    ? portalTranslate('T_POWER_ON')
                    : data.devicePower === '0'
                    ? portalTranslate('T_POWER_OFF')
                    : data.devicePower
            setField('devicePower', powerLabel)
            setField('batteryVoltage', data.batteryVoltage)
            setField('batteryPercent', data.batteryPercent ? `${data.batteryPercent} %` : data.batteryPercent)
            setField('tubeRate', data.tubeRate)
            setField('tubeDoseRate', data.tubeDoseRate)
            setField('tubePulseCount', data.tubePulseCount)
            if (data.measurementAgeMs !== null && data.measurementAgeMs !== undefined) {
                lastMeasurementSeconds = (data.measurementAgeMs / 1000).toFixed(1)
            } else {
                lastMeasurementSeconds = null
            }
            updateMeasurementAgeDisplay()
        } catch (err) {
            console.warn('Device info refresh failed', err)
        }
    }

    document.addEventListener('portal-locale-ready', updateMeasurementAgeDisplay)
    document.addEventListener('DOMContentLoaded', () => {
        if (!hasDeviceInfo()) {
            return
        }
        refreshDeviceInfo()
        setInterval(refreshDeviceInfo, REFRESH_INTERVAL_MS)
    })
})()
