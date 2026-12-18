// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    // Raw firmware bytes per POST /radpro-update/chunk request (base64 grows each body to 4 kB).
    const CHUNK_SIZE_BYTES = 3072
    // Status poll period in milliseconds.
    const POLL_INTERVAL_MS = 1500
    // GitHub REST endpoint for the newest stable release (drafts and prereleases are excluded by GitHub).
    // The browser fetches it directly (the API sends Access-Control-Allow-Origin: *); the bridge makes no
    // request. Unauthenticated clients may make 60 requests per hour, so the page asks once per load.
    const LATEST_RELEASE_URL = 'https://api.github.com/repos/Gissio/radpro/releases/latest'
    // Upstream repository; release, terms and device guide links are built from it.
    const REPOSITORY_URL = 'https://github.com/Gissio/radpro'
    // Requests to GitHub carry no Referer, so the portal URL is not sent along.
    const GITHUB_FETCH_OPTIONS = { referrerPolicy: 'no-referrer', credentials: 'omit' }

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
     * @param {Object<string, string>} [params={}] Values for {placeholder} tokens in the translation.
     * @returns {string} The translation, or '' when portalTranslate() is missing or has no entry.
     */
    const tr = (key, params = {}) => {
        if (typeof portalTranslate !== 'function') {
            return ''
        }
        const value = portalTranslate(key, params)
        return value === key ? '' : value
    }

    /**
     * Sets an element's text unless the translation is still missing, so the template's default text stays
     * visible until the locale has loaded.
     *
     * @param {string} id Element id.
     * @param {string} text Translated text; '' keeps the current text.
     * @returns {void}
     */
    const setTranslatedText = (id, text) => {
        if (text) {
            el(id).textContent = text
        }
    }

    /**
     * Parses a stable Rad Pro release number the way the bridge does (UpdatePolicy.h parseVersion()).
     *
     * @param {*} text Release such as '3.2' or '3.1.1', optionally prefixed with 'Rad Pro ' as in the
     *     detector's firmware field.
     * @returns {number[]|null} [major, minor, patch] with patch 0 when omitted, or null for anything else
     *     (test builds, suffixes, missing values).
     */
    function parseVersion(text) {
        if (typeof text !== 'string') {
            return null
        }
        const match = /^(?:Rad Pro )?(\d{1,3})\.(\d{1,3})(?:\.(\d{1,3}))?$/.exec(text)
        if (!match) {
            return null
        }
        return [Number(match[1]), Number(match[2]), Number(match[3] || 0)]
    }

    /**
     * Orders two parsed releases.
     *
     * @param {number[]|null} a First release from parseVersion().
     * @param {number[]|null} b Second release from parseVersion().
     * @returns {number|null} Negative if a is older, 0 if equal, positive if newer; null when either is unknown.
     */
    function compareVersions(a, b) {
        if (!a || !b) {
            return null
        }
        for (let index = 0; index < 3; index++) {
            if (a[index] !== b[index]) {
                return a[index] - b[index]
            }
        }
        return 0
    }

    // Last GET /radpro-update/status reply, or null while the status is unknown (fails closed).
    let state = null
    // True while this page runs a request that changes the update state.
    let uploading = false
    let initializedLocales = false
    // Last error reported by the server or a request; kept until the next install attempt.
    let shownError = ''
    // True after an install attempt of this page failed before 'start' was requested (download, begin or a
    // chunk). The detector was not touched then, and the status line says so instead of the stale phase.
    let failedBeforeFlash = false
    // Phases in which no flash operation runs or has run since the last upload began.
    const PRE_FLASH_PHASES = ['idle', 'uploading', 'staged']
    // Newest upstream release: undefined while the check runs, null after a failed check, else
    // { version, url } with the tag and its release page.
    let latest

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
        const image = selected()
        const ready = !locked && !!state?.supported && el('updateConfirm').checked && !!image
        el('updateInstallation').hidden = !showInstallation
        el('updateScope').hidden = !showInstallation
        el('updateError').hidden = !!state && !showInstallation
        el('updateSupport').hidden = !el('updateSupport').textContent
        el('updateSupport').className = state && !state.supported ? 'update-support--unsupported' : ''
        el('updateAvailability').hidden = !el('updateAvailability').textContent
        el('updateLocale').disabled = locked || !state?.supported
        el('updateFile').disabled = locked || !state?.supported
        el('updateConfirm').disabled = locked
        el('updateAuto').disabled = !ready
        el('updateStart').disabled = !ready || !el('updateFile').files.length
        el('updateCancel').disabled = uploading || !!state?.busy || !!state?.recoveryRequired
        el('updateRetry').hidden = !state?.recoveryRequired || state.busy || state.uploaded !== state.expected
        el('updateRetry').disabled = uploading
        el('updateDownload').hidden = !image || locked
        if (image) {
            el('updateDownload').href = image.url
            el('updateDownload').download = image.filename
        }
    }

    /**
     * Builds the support and availability messages from the detector firmware, the release the bridge
     * installs (state.version) and the newest upstream release.
     *
     * @returns {{support: string, availability: string}} Translated texts; '' when nothing applies.
     */
    function describeVersions() {
        const version = state?.version || ''
        const target = parseVersion(version)
        const installed = compareVersions(parseVersion(state?.firmware), target)
        const messages = []
        let support = ''
        if (state) {
            support = tr(state.supported ? 'T_RADPRO_SUPPORTED' : 'T_RADPRO_NOT_SUPPORTED')
        }
        if (installed !== null && installed > 0) {
            // The bridge refuses downgrades; explain that instead of the generic refusal.
            support = tr('T_RADPRO_INSTALLED_NEWER', { version })
        } else if (state?.supported && installed === 0) {
            messages.push(tr('T_RADPRO_UP_TO_DATE', { version }))
        } else if (state?.supported && installed !== null) {
            messages.push(tr('T_RADPRO_UPDATE_AVAILABLE', { version }))
        }
        const upstream = latest ? compareVersions(parseVersion(latest.version), target) : null
        if (upstream !== null && upstream > 0) {
            messages.push(tr('T_RADPRO_LATEST_NEWER', { latest: latest.version, version }))
        }
        return { support, availability: messages.filter(Boolean).join(' ') }
    }

    /**
     * Renders the version rows, version-dependent texts and links, and the support and availability
     * messages. Texts are written with textContent only; nothing from GitHub is parsed as HTML.
     *
     * @returns {void}
     */
    function renderVersions() {
        const version = state?.version || ''
        el('updateTarget').textContent = version || '—'
        if (latest) {
            el('updateLatestLink').textContent = latest.version
            el('updateLatestLink').href = latest.url
            el('updateLatestStatus').textContent = ''
        } else {
            el('updateLatestStatus').textContent = tr(latest === null ? 'T_RADPRO_LATEST_UNKNOWN' : 'T_RADPRO_LATEST_CHECKING')
        }
        el('updateLatestLink').hidden = !latest
        if (version) {
            setTranslatedText('updateScope', tr('T_RADPRO_SCOPE', { version }))
            setTranslatedText('updateConfirmText', tr('T_RADPRO_CONFIRM', { version }))
            // Upstream tags every release, so terms and guides match the installed version.
            el('updateTerms').href = REPOSITORY_URL + '/blob/' + encodeURIComponent(version) + '/docs/legal.md'
            el('updateGuides').href = REPOSITORY_URL + '/tree/' + encodeURIComponent(version) + '/docs/devices'
        }
        const { support, availability } = describeVersions()
        el('updateSupport').textContent = support
        el('updateAvailability').textContent = availability
    }

    /**
     * Fills #updateLocale once with the offered locales and preselects the language of the running detector
     * firmware, else the portal language, else the first entry.
     *
     * @returns {void}
     */
    function initializeLocales() {
        if (initializedLocales || !state?.locales?.length) {
            return
        }
        for (const image of state.locales) {
            const option = document.createElement('option')
            option.value = option.textContent = image.locale
            el('updateLocale').appendChild(option)
        }
        const candidates = [state.locale, document.documentElement.lang === 'de' ? 'de' : 'en']
        const locale = candidates.find((candidate) => state.locales.some((item) => item.locale === candidate))
        if (locale) {
            el('updateLocale').value = locale
        }
        initializedLocales = true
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
     * Fetches GET /radpro-update/status and renders model, firmware, versions, locale options (once),
     * progress and errors, then refreshes the controls. On failure, state becomes null so every action locks.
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
            initializeLocales()
            if (!uploading) {
                el('updateProgress').value = state.progress || 0
                el('updateStatus').textContent =
                    failedBeforeFlash && PRE_FLASH_PHASES.includes(state.phase)
                        ? tr('T_RADPRO_NOT_FLASHED')
                        : tr('T_RADPRO_PHASE_' + state.phase.toUpperCase(), { version: state.version || '' })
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
        renderVersions()
        refreshControls()
    }

    /**
     * Asks GitHub for the newest stable Rad Pro release and renders the result. Only the tag is used; it must
     * be a plain release number, so the link and comparisons never carry unexpected text.
     *
     * @returns {Promise<void>} Resolves after rendering; never rejects (latest becomes null on any failure).
     */
    async function checkLatest() {
        try {
            const response = await fetch(LATEST_RELEASE_URL, GITHUB_FETCH_OPTIONS)
            if (!response.ok) {
                throw new Error('HTTP ' + response.status)
            }
            const release = await response.json()
            const version = typeof release?.tag_name === 'string' ? release.tag_name : ''
            if (!parseVersion(version) || release.draft || release.prerelease) {
                throw new Error('No stable release')
            }
            latest = { version, url: REPOSITORY_URL + '/releases/tag/' + encodeURIComponent(version) }
        } catch (error) {
            latest = null
        }
        renderVersions()
        refreshControls()
    }

    /**
     * Stages firmware bytes on the bridge: 'begin', then CHUNK_SIZE_BYTES base64 chunks with their byte offset.
     * Sends no detector command; the bridge discards the staged file when a chunk cannot be stored.
     *
     * @param {Object} image Selected image from state.locales.
     * @param {Uint8Array} bytes Complete image; its length must equal image.size.
     * @returns {Promise<void>} Resolves when every byte is staged.
     * @throws {Error} When the bridge refuses a step or a request fails.
     */
    async function stage(image, bytes) {
        await post('begin', { locale: image.locale })
        for (let offset = 0; offset < bytes.length; offset += CHUNK_SIZE_BYTES) {
            const block = bytes.subarray(offset, offset + CHUNK_SIZE_BYTES)
            const encoded = btoa(String.fromCharCode(...block))
            await post('chunk', { offset: String(offset), data: encoded })
            el('updateProgress').value = ((offset + block.length) * 100) / bytes.length
            el('updateStatus').textContent = tr('T_RADPRO_PHASE_UPLOADING')
        }
    }

    /**
     * Runs one install attempt: locks the controls, obtains the image bytes, stages them and requests 'start'
     * with the confirmed release (the bridge verifies size and SHA-256 before flashing). Errors are kept in
     * shownError; a failure before 'start' was sent sets failedBeforeFlash. The status is polled afterwards
     * in every case.
     *
     * @param {Object} image Selected image from state.locales.
     * @param {function(): Promise<Uint8Array>} loadBytes Supplies the complete image; rejects with a
     *     user-facing message.
     * @returns {Promise<void>} Resolves when the attempt finished, failed or was refused.
     */
    async function attempt(image, loadBytes) {
        const version = state.version
        uploading = true
        failedBeforeFlash = false
        shownError = ''
        el('updateError').textContent = ''
        refreshControls()
        // Set once 'start' is sent: from then on a lost reply may mean the bridge is already flashing.
        let startRequested = false
        try {
            await stage(image, await loadBytes())
            startRequested = true
            await post('start', { confirm: version })
        } catch (error) {
            shownError = error.message
            failedBeforeFlash = !startRequested
        } finally {
            uploading = false
            await poll()
        }
    }

    /**
     * @param {Object|undefined} image Selected image.
     * @returns {boolean} True when an install may start: supported idle detector, accepted terms, an image
     *     and no running request.
     */
    const canInstall = (image) => !uploading && !!state?.supported && !state.busy && el('updateConfirm').checked && !!image

    /**
     * Downloads the selected image from its commit-pinned upstream URL in the browser and installs it.
     *
     * @returns {Promise<void>} Resolves when the attempt finished; never rejects.
     */
    async function installDownload() {
        const image = selected()
        if (!canInstall(image)) {
            return
        }
        await attempt(image, async () => {
            el('updateStatus').textContent = tr('T_RADPRO_DOWNLOADING')
            let response
            try {
                response = await fetch(image.url, GITHUB_FETCH_OPTIONS)
            } catch (error) {
                throw new Error(tr('T_RADPRO_DOWNLOAD_FAILED') || error.message)
            }
            if (!response.ok) {
                throw new Error(tr('T_RADPRO_DOWNLOAD_FAILED') || 'HTTP ' + response.status)
            }
            const bytes = new Uint8Array(await response.arrayBuffer())
            // Cheap early check; the bridge still verifies size and SHA-256 before entering the bootloader.
            if (bytes.length !== image.size) {
                throw new Error(tr('T_RADPRO_DOWNLOAD_MISMATCH') || 'Unexpected firmware size')
            }
            return bytes
        })
    }

    /**
     * Installs the file selected in #updateFile. It must match the chosen image's filename and size (bytes)
     * exactly; otherwise nothing is sent to the bridge.
     *
     * @returns {Promise<void>} Resolves when the attempt finished, failed or was refused; never rejects.
     */
    async function installFile() {
        const image = selected()
        const file = el('updateFile').files[0]
        if (!canInstall(image) || !file) {
            return
        }
        if (file.name !== image.filename || file.size !== image.size) {
            el('updateError').textContent = tr('T_RADPRO_WRONG_FILE')
            return
        }
        await attempt(image, async () => new Uint8Array(await file.arrayBuffer()))
    }

    el('updateLocale').addEventListener('change', () => {
        el('updateFile').value = ''
        refreshControls()
    })
    el('updateFile').addEventListener('change', refreshControls)
    el('updateConfirm').addEventListener('change', refreshControls)
    el('updateAuto').addEventListener('click', installDownload)
    el('updateStart').addEventListener('click', installFile)
    // Cancel discards the staged image; Retry re-sends 'start' for a fully uploaded image after a failure.
    for (const [id, action] of [
        ['updateCancel', 'cancel'],
        ['updateRetry', 'start']
    ]) {
        el(id).addEventListener('click', async () => {
            uploading = true
            failedBeforeFlash = false
            refreshControls()
            try {
                await post(action, action === 'start' ? { confirm: state?.version || '' } : {})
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
    checkLatest()
    document.addEventListener('portal-locale-ready', poll)
    setInterval(poll, POLL_INTERVAL_MS)
})()
