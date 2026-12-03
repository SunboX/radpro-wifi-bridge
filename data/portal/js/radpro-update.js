// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    // Raw firmware bytes per POST /radpro-update/chunk request (base64 grows each body to 4 kB).
    const CHUNK_SIZE_BYTES = 3072
    // Status poll period in milliseconds.
    const POLL_INTERVAL_MS = 1500
    // Rad Pro version of the bundled firmware catalog; the server requires it as explicit confirmation.
    const CONFIRM_VERSION = '3.1.1'

    /**
     * Looks up a DOM element by id. The page template provides every id this script uses.
     *
     * @param {string} id Element id.
     * @returns {HTMLElement} The element.
     */
    const el = (id) => document.getElementById(id)

    /**
     * Translates a key, treating an untranslated key as empty text.
     *
     * @param {string} key Translation key.
     * @returns {string} The translation, or '' when portalTranslate() is missing or has no entry.
     */
    const tr = (key) => {
        const value = typeof portalTranslate === 'function' ? portalTranslate(key) : ''
        return value === key ? '' : value
    }
    // Last GET /radpro-update/status reply, or null while the status is unknown (fails closed).
    let state = null
    // True while this page runs a request that changes the update state.
    let uploading = false
    let initializedLocales = false
    // Last error reported by the server or a request; kept until the next install attempt.
    let shownError = ''

    /**
     * Returns the firmware image offered for the locale chosen in #updateLocale.
     *
     * @returns {Object|undefined} Image with locale, filename, size (bytes) and url, or undefined when none matches.
     */
    const selected = () => state?.locales?.find((item) => item.locale === el('updateLocale').value)

    /**
     * Updates visibility and enabled state of every control from state, uploading and the form
     * inputs. Controls lock while a request runs, the bridge is busy, or recovery is required;
     * recovery controls stay visible even when the detector is no longer supported.
     *
     * @returns {void}
     */
    function refreshControls() {
        const locked = uploading || !state || state.busy || state.recoveryRequired
        // Keep recovery available if a detector disconnects during an update.
        const showInstallation = !!(state?.supported || state?.busy || state?.recoveryRequired || uploading)
        el('updateInstallation').hidden = !showInstallation
        el('updateScope').hidden = !showInstallation
        el('updateError').hidden = !!state && !showInstallation
        el('updateSupport').hidden = !el('updateSupport').textContent
        el('updateSupport').className = state && !state.supported ? 'update-support--unsupported' : ''
        el('updateLocale').disabled = locked || !state?.supported
        el('updateFile').disabled = locked || !state?.supported
        el('updateConfirm').disabled = locked
        el('updateStart').disabled = locked || !state?.supported || !el('updateConfirm').checked || !el('updateFile').files.length
        el('updateCancel').disabled = uploading || !!state?.busy || !!state?.recoveryRequired
        el('updateRetry').hidden = !state?.recoveryRequired || state.busy || state.uploaded !== state.expected
        el('updateRetry').disabled = uploading
        const image = selected()
        el('updateDownload').hidden = !image || locked
        if (image) {
            el('updateDownload').href = image.url
            el('updateDownload').download = image.filename
        }
    }

    /**
     * POSTs a form-encoded request with the CSRF token to /radpro-update/<action>.
     *
     * @param {string} action Endpoint name: 'begin', 'chunk', 'start' or 'cancel'.
     * @param {Object<string, string>} [fields={}] Additional form fields.
     * @returns {Promise<void>} Resolves when the server answered with ok: true.
     * @throws {Error} When the status is not OK or the reply lacks ok; the message is the reply's error field.
     */
    async function post(action, fields = {}) {
        const response = await fetch('/radpro-update/' + action, {
            method: 'POST',
            body: new URLSearchParams({ csrf: el('csrfToken').value, ...fields }),
            cache: 'no-store'
        })
        const data = await response.json()
        if (!response.ok || !data.ok) {
            throw new Error(data.error || tr('T_REQUEST_FAILED') || 'Request failed')
        }
    }

    /**
     * Fetches GET /radpro-update/status and renders model, firmware, support state, locale
     * options (once), progress and errors, then refreshes the controls. On failure, state
     * becomes null so every action locks.
     *
     * @returns {Promise<void>} Resolves when the poll finished; never rejects.
     */
    async function poll() {
        try {
            const response = await fetch('/radpro-update/status', { cache: 'no-store' })
            if (!response.ok) {
                throw new Error(tr('T_STATUS_REQUEST_FAILED') || 'Status request failed')
            }
            state = await response.json()
            el('updateModel').textContent = state.model || '—'
            el('updateFirmware').textContent = state.firmware || '—'
            el('updateSupport').textContent = tr(state.supported ? 'T_RADPRO_SUPPORTED' : 'T_RADPRO_NOT_SUPPORTED')
            if (!initializedLocales && state.locales?.length) {
                for (const image of state.locales) {
                    const option = document.createElement('option')
                    option.value = option.textContent = image.locale
                    el('updateLocale').appendChild(option)
                }
                const locale = document.documentElement.lang === 'de' ? 'de' : 'en'
                if (state.locales.some((item) => item.locale === locale)) {
                    el('updateLocale').value = locale
                }
                initializedLocales = true
            }
            if (!uploading) {
                el('updateProgress').value = state.progress || 0
                el('updateStatus').textContent = tr('T_RADPRO_PHASE_' + state.phase.toUpperCase())
            }
            if (state.error) {
                shownError = state.error
            }
            el('updateError').textContent = shownError
        } catch (error) {
            // Fail closed when status is unavailable. Do not replace in-flight flash messages.
            state = null
            el('updateError').textContent = error.message
        }
        refreshControls()
    }

    /**
     * Uploads the selected firmware file and starts flashing. The file must match the chosen
     * image's filename and size (bytes) exactly. Sends 'begin', then CHUNK_SIZE_BYTES base64
     * chunks with their byte offset, then 'start' with the confirmation version. Errors are kept
     * in shownError; the status is polled afterwards in every case.
     *
     * @returns {Promise<void>} Resolves when the upload finished, failed or was refused.
     */
    async function install() {
        const image = selected()
        const file = el('updateFile').files[0]
        if (!state?.supported || state.busy || !el('updateConfirm').checked || !image || !file) {
            return
        }
        if (file.name !== image.filename || file.size !== image.size) {
            el('updateError').textContent = tr('T_RADPRO_WRONG_FILE')
            return
        }
        uploading = true
        shownError = ''
        el('updateError').textContent = ''
        refreshControls()
        try {
            await post('begin', { locale: image.locale })
            const bytes = new Uint8Array(await file.arrayBuffer())
            for (let offset = 0; offset < bytes.length; offset += CHUNK_SIZE_BYTES) {
                const block = bytes.subarray(offset, offset + CHUNK_SIZE_BYTES)
                const encoded = btoa(String.fromCharCode(...block))
                await post('chunk', { offset: String(offset), data: encoded })
                el('updateProgress').value = ((offset + block.length) * 100) / bytes.length
                el('updateStatus').textContent = tr('T_RADPRO_PHASE_UPLOADING')
            }
            await post('start', { confirm: CONFIRM_VERSION })
        } catch (error) {
            shownError = error.message
        } finally {
            uploading = false
            await poll()
        }
    }

    el('updateLocale').addEventListener('change', () => {
        el('updateFile').value = ''
        refreshControls()
    })
    el('updateFile').addEventListener('change', refreshControls)
    el('updateConfirm').addEventListener('change', refreshControls)
    el('updateStart').addEventListener('click', install)
    // Cancel discards the staged image; Retry re-sends 'start' for a fully uploaded image after a failure.
    for (const [id, action] of [
        ['updateCancel', 'cancel'],
        ['updateRetry', 'start']
    ]) {
        el(id).addEventListener('click', async () => {
            uploading = true
            refreshControls()
            try {
                await post(action, action === 'start' ? { confirm: CONFIRM_VERSION } : {})
                shownError = ''
            } catch (error) {
                shownError = error.message
            } finally {
                uploading = false
                await poll()
            }
        })
    }
    poll()
    document.addEventListener('portal-locale-ready', poll)
    setInterval(poll, POLL_INTERVAL_MS)
})()
