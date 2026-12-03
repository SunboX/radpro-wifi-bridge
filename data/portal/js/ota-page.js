// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    // Status poll period while the OTA page is open.
    const POLL_INTERVAL_MS = 4000
    // Raw bytes per upload chunk (base64 grows each request body to about 21.8 kB).
    const UPLOAD_CHUNK_SIZE = 16384

    const els = {
        currentVersion: document.getElementById('otaCurrentVersion'),
        latestVersion: document.getElementById('otaLatestVersion'),
        latestStatus: document.getElementById('otaLatestStatus'),
        statusText: document.getElementById('otaStatusText'),
        progressFill: document.getElementById('otaProgressFill'),
        progressNumbers: document.getElementById('otaProgressNumbers'),
        fetchBtn: document.getElementById('otaFetchBtn'),
        cancelBtn: document.getElementById('otaCancelBtn'),
        fileInput: document.getElementById('otaFileInput'),
        uploadBtn: document.getElementById('otaUploadBtn'),
        uploadMessage: document.getElementById('otaUploadMessage'),
        csrfToken: document.getElementById('csrfToken')
    }

    let pollTimer = null
    let manualBusy = false

    /**
     * Formats a byte count with binary (1024) steps as B, KB, MB or GB. Values of 10 and above,
     * and plain bytes, have no decimals; smaller values have one.
     *
     * @param {number} bytes Size in bytes.
     * @returns {string} Human-readable size, for example '1.5 MB'; '0 B' for zero or missing input.
     */
    const formatBytes = (bytes) => {
        if (!bytes) {
            return '0 B'
        }
        const units = ['B', 'KB', 'MB', 'GB']
        let unit = 0
        let value = bytes
        while (value >= 1024 && unit < units.length - 1) {
            value /= 1024
            unit++
        }
        const fixed = value >= 10 || unit === 0 ? value.toFixed(0) : value.toFixed(1)
        return `${fixed} ${units[unit]}`
    }

    /**
     * Encodes binary data as base64.
     *
     * @param {Uint8Array} chunk Bytes to encode.
     * @returns {string} Base64 text.
     */
    const chunkToBase64 = (chunk) => {
        let binary = ''
        // String.fromCharCode.apply() passes every byte as an argument; 32 KiB slices stay below
        // the engines' argument count limits.
        const max = 0x8000
        for (let i = 0; i < chunk.length; i += max) {
            const sub = chunk.subarray(i, i + max)
            binary += String.fromCharCode.apply(null, sub)
        }
        return btoa(binary)
    }

    /**
     * Reads the CSRF token rendered into the hidden #csrfToken field.
     *
     * @returns {string} The token, or '' when the field is missing.
     */
    const csrfToken = () => (els.csrfToken && els.csrfToken.value) || ''

    /**
     * Appends the csrf query parameter to a URL.
     *
     * @param {string} url Relative endpoint URL, with or without a query string.
     * @returns {string} The URL with '&csrf=' or '?csrf=' and the encoded token.
     */
    const withCsrf = (url) => {
        const separator = url.includes('?') ? '&' : '?'
        return `${url}${separator}csrf=${encodeURIComponent(csrfToken())}`
    }

    /**
     * Sends a request with the CSRF token and a JSON content type and parses the JSON reply.
     *
     * @param {string} url Endpoint URL, for example '/ota/fetch'.
     * @param {RequestInit} [options={}] fetch() options merged over the default headers.
     * @returns {Promise<Object>} The parsed reply, or {} when it is empty or not JSON.
     * @throws {Error} When the response status is not OK; the message is the reply's error field or the status text.
     */
    const sendJson = async (url, options = {}) => {
        const response = await fetch(withCsrf(url), Object.assign({ headers: { 'Content-Type': 'application/json' } }, options))
        let data = null
        try {
            data = await response.json()
        } catch (err) {
            data = null
        }
        if (!response.ok) {
            const message = (data && data.error) || response.statusText || portalTranslate('T_REQUEST_FAILED')
            throw new Error(message)
        }
        return data || {}
    }

    /**
     * POSTs a text/plain body with the CSRF token and parses the JSON reply.
     *
     * @param {string} url Endpoint URL, for example '/ota/upload/part/chunk'.
     * @param {string} body Request body (manifest JSON or a base64 chunk).
     * @returns {Promise<Object>} The parsed reply, or {} when it is empty or not JSON.
     * @throws {Error} When the response status is not OK; the message is the reply's error field or the status text.
     */
    const sendPlain = async (url, body) => {
        const response = await fetch(withCsrf(url), {
            method: 'POST',
            headers: { 'Content-Type': 'text/plain' },
            body
        })
        let data = null
        try {
            data = await response.json()
        } catch (err) {
            data = null
        }
        if (!response.ok) {
            const message = (data && data.error) || response.statusText || portalTranslate('T_REQUEST_FAILED')
            throw new Error(message)
        }
        return data || {}
    }

    /**
     * Schedules the next fetchStatus() call after POLL_INTERVAL_MS, replacing a pending one.
     *
     * @returns {void}
     */
    const schedulePoll = () => {
        clearTimeout(pollTimer)
        pollTimer = setTimeout(fetchStatus, POLL_INTERVAL_MS)
    }

    /**
     * Shows text in #otaStatusText.
     *
     * @param {string} textKeyOrValue Literal text, or a translation key when vars is given.
     * @param {Object<string, *>} [vars] Placeholder values; when present, textKeyOrValue is translated.
     * @returns {void}
     */
    const setStatusLine = (textKeyOrValue, vars) => {
        if (!els.statusText) {
            return
        }
        const text = vars ? portalTranslate(textKeyOrValue, vars) : textKeyOrValue
        els.statusText.textContent = text
    }

    /**
     * Updates the progress bar width and the "written / total" label.
     *
     * @param {number} written Bytes written so far.
     * @param {number} total Total bytes; 0 resets the bar and clears the label.
     * @returns {void}
     */
    const updateProgress = (written, total) => {
        if (!els.progressFill || !els.progressNumbers) {
            return
        }
        if (!total) {
            els.progressFill.style.width = '0%'
            els.progressNumbers.textContent = ''
            return
        }
        const pct = Math.min(100, Math.round((written / total) * 100))
        els.progressFill.style.width = `${pct}%`
        els.progressNumbers.textContent = `${formatBytes(written)} / ${formatBytes(total)}`
    }

    /**
     * Shows a message next to the latest available version.
     *
     * @param {string} message Text to show; empty clears it.
     * @param {boolean} isError True to add the 'error' class.
     * @returns {void}
     */
    const setLatestStatus = (message, isError) => {
        if (!els.latestStatus) {
            return
        }
        els.latestStatus.textContent = message || ''
        if (isError) {
            els.latestStatus.classList.add('error')
        } else {
            els.latestStatus.classList.remove('error')
        }
    }

    /**
     * Shows a message below the manual upload controls.
     *
     * @param {string} message Text to show; empty clears it.
     * @param {boolean} [isError] True to add the 'error' class.
     * @returns {void}
     */
    const setUploadMessage = (message, isError) => {
        if (!els.uploadMessage) {
            return
        }
        els.uploadMessage.textContent = message || ''
        els.uploadMessage.classList.toggle('error', !!isError)
    }

    /**
     * Renders a GET /ota/status reply: current and latest version, version lookup error,
     * button and file input states, status text and progress. Controls are disabled while an
     * OTA task is busy or a manual upload runs.
     *
     * @param {Object} payload Status reply with currentVersion, latestVersion, latestError and an ota object
     *     (busy, taskActive, message, needsReboot, lastError, bytesWritten, bytesTotal).
     * @returns {void}
     */
    const updateStatusView = (payload) => {
        const ota = payload.ota || {}
        const busy = !!(ota.busy || ota.taskActive)

        if (els.currentVersion) {
            const current = payload.currentVersion || '—'
            els.currentVersion.textContent = current
        }

        if (els.latestVersion) {
            const latest = payload.latestVersion || '—'
            els.latestVersion.textContent = latest
        }

        if (payload.latestError) {
            setLatestStatus(payload.latestError, true)
        } else {
            setLatestStatus('', false)
        }

        if (els.fetchBtn) {
            els.fetchBtn.disabled = busy
        }
        if (els.cancelBtn) {
            els.cancelBtn.disabled = !busy
        }
        if (els.uploadBtn) {
            els.uploadBtn.disabled = busy || manualBusy
        }
        if (els.fileInput) {
            els.fileInput.disabled = busy || manualBusy
        }

        let statusText = ota.message || ''
        if (!statusText.length) {
            statusText = busy ? portalTranslate('T_REMOTE_STATUS_WORKING') : portalTranslate('T_REMOTE_STATUS_IDLE')
        }
        if (ota.needsReboot) {
            statusText = portalTranslate('T_REMOTE_STATUS_SUCCESS')
        } else if (ota.lastError && !busy) {
            statusText = ota.lastError
        }
        setStatusLine(statusText)

        updateProgress(ota.bytesWritten || 0, ota.bytesTotal || 0)
    }

    /**
     * Fetches GET /ota/status, renders it and schedules the next poll, also after errors.
     * Errors are shown in the latest-version status line.
     *
     * @returns {Promise<void>} Resolves when the poll finished; never rejects.
     */
    const fetchStatus = async () => {
        try {
            const response = await fetch('/ota/status')
            if (!response.ok) {
                throw new Error(`HTTP ${response.status}`)
            }
            const data = await response.json()
            updateStatusView(data)
        } catch (err) {
            setLatestStatus(err.message, true)
        } finally {
            schedulePoll()
        }
    }

    /**
     * Starts the online update with POST /ota/fetch. The status poll reports progress.
     *
     * @returns {Promise<void>} Resolves when the request finished; errors are shown in the status line.
     */
    const triggerRemoteUpdate = async () => {
        if (!els.fetchBtn || els.fetchBtn.disabled) {
            return
        }
        try {
            els.fetchBtn.disabled = true
            setStatusLine(portalTranslate('T_REMOTE_STATUS_WORKING'))
            await sendJson('/ota/fetch', { method: 'POST' })
        } catch (err) {
            setStatusLine(err.message)
        } finally {
            els.fetchBtn.disabled = false
        }
    }

    /**
     * Cancels the running update with POST /ota/cancel.
     *
     * @returns {Promise<void>} Resolves when the request finished; errors are shown in the status line.
     */
    const cancelRemoteUpdate = async () => {
        if (!els.cancelBtn || els.cancelBtn.disabled) {
            return
        }
        try {
            await sendJson('/ota/cancel', { method: 'POST' })
        } catch (err) {
            setStatusLine(err.message)
        }
    }

    /**
     * Checks the preconditions of a manual upload and shows an error message when one fails:
     * a file is selected, the upload button is enabled, and JSZip is loaded.
     *
     * @returns {boolean} True when the upload may start.
     */
    const ensureReadyForUpload = () => {
        if (!els.fileInput || !els.fileInput.files.length) {
            setUploadMessage(portalTranslate('T_MANUAL_NO_FILE'), true)
            return false
        }
        if (els.uploadBtn && els.uploadBtn.disabled) {
            setUploadMessage(portalTranslate('T_MANUAL_BUSY'), true)
            return false
        }
        if (typeof JSZip === 'undefined') {
            setUploadMessage(portalTranslate('T_MANUAL_NO_JSZIP'), true)
            return false
        }
        return true
    }

    /**
     * Finds the first file whose name ends in manifest.json inside an update ZIP.
     *
     * @param {JSZip} zip Loaded ZIP archive.
     * @returns {?JSZipObject} The manifest entry, or null when the ZIP has none.
     */
    const findManifestFile = (zip) => {
        const candidates = zip.file(/manifest\.json$/i)
        return candidates && candidates.length ? candidates[0] : null
    }

    /**
     * Uploads a firmware ZIP from #otaFileInput. Reads manifest.json (ESP Web Tools format) and
     * sends it to POST /ota/upload/begin, then streams each part of the first build through
     * /ota/upload/part/begin, /ota/upload/part/chunk (base64, UPLOAD_CHUNK_SIZE raw bytes each)
     * and /ota/upload/part/finish, and completes with /ota/upload/finish. On any error the
     * upload is cancelled with POST /ota/cancel and the message is shown.
     *
     * @returns {Promise<void>} Resolves when the upload finished or failed; never rejects.
     */
    const handleManualUpload = async () => {
        if (!ensureReadyForUpload()) {
            return
        }
        manualBusy = true
        if (els.uploadBtn) {
            els.uploadBtn.disabled = true
        }
        setUploadMessage('', false)

        try {
            const file = els.fileInput.files[0]
            const zip = await JSZip.loadAsync(file)
            const manifestEntry = findManifestFile(zip)
            if (!manifestEntry) {
                throw new Error(portalTranslate('T_MANUAL_BAD_ZIP'))
            }
            const manifestText = await manifestEntry.async('string')
            const manifest = JSON.parse(manifestText)
            const builds = manifest.builds || []
            if (!builds.length || !builds[0].parts || !builds[0].parts.length) {
                throw new Error(portalTranslate('T_MANUAL_BAD_ZIP'))
            }

            await sendPlain('/ota/upload/begin', manifestText)

            for (const part of builds[0].parts) {
                const partPath = part.path
                const entry = zip.file(partPath)
                if (!entry) {
                    throw new Error(portalTranslate('T_MANUAL_PART_MISSING', { path: partPath }))
                }
                const data = new Uint8Array(await entry.async('uint8array'))
                await sendJson(
                    `/ota/upload/part/begin?path=${encodeURIComponent(partPath)}&offset=${encodeURIComponent(part.offset || 0)}&size=${data.length}`,
                    { method: 'POST' }
                )
                setUploadMessage(portalTranslate('T_MANUAL_UPLOADING', { path: partPath }))
                for (let i = 0; i < data.length; i += UPLOAD_CHUNK_SIZE) {
                    const slice = data.subarray(i, Math.min(i + UPLOAD_CHUNK_SIZE, data.length))
                    const base64 = chunkToBase64(slice)
                    await sendPlain('/ota/upload/part/chunk', base64)
                }
                await sendJson(`/ota/upload/part/finish?path=${encodeURIComponent(partPath)}`, { method: 'POST' })
            }

            await sendJson('/ota/upload/finish', { method: 'POST' })
            setUploadMessage(portalTranslate('T_MANUAL_DONE'), false)
        } catch (err) {
            console.error('OTA upload failed', err)
            setUploadMessage(err.message || portalTranslate('T_REMOTE_STATUS_ERROR'), true)
            try {
                await sendJson('/ota/cancel', { method: 'POST' })
            } catch (cancelErr) {
                console.warn('Failed to cancel OTA upload', cancelErr)
            }
        } finally {
            manualBusy = false
            if (els.uploadBtn) {
                els.uploadBtn.disabled = false
            }
        }
    }

    if (els.fetchBtn) {
        els.fetchBtn.addEventListener('click', triggerRemoteUpdate)
    }
    if (els.cancelBtn) {
        els.cancelBtn.addEventListener('click', cancelRemoteUpdate)
    }
    if (els.uploadBtn) {
        els.uploadBtn.addEventListener('click', handleManualUpload)
    }

    fetchStatus()
})()
