// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    const consoleEl = document.getElementById('logConsole')
    if (!consoleEl) {
        return
    }

    const statusEl = document.getElementById('logStatus')
    const autoScrollToggle = document.getElementById('autoScrollToggle')
    const copyBtn = document.getElementById('copyLogsButton')
    const clearBtn = document.getElementById('clearLogsButton')

    /**
     * Translates a key through portalTranslate() when the locale loader is present.
     *
     * @param {string} key Translation key.
     * @param {Object<string, *>} [params] Placeholder values.
     * @returns {string} The translated text, or the key when no translator is available.
     */
    const translate = (key, params) => (typeof window.portalTranslate === 'function' ? window.portalTranslate(key, params) : key)
    let autoScroll = true
    let refreshHandle = null
    let isFetching = false
    // Highest log entry id received; sent as ?after= so the bridge returns only newer lines.
    let lastSeenId = 0

    /**
     * Returns the maximum number of lines to keep in the console.
     *
     * @param {Object} payload /logs.json response; its count field is the bridge's ring buffer size.
     * @returns {number} payload.count when it is a positive number, otherwise 400.
     */
    function lineCountLimit(payload) {
        if (payload && Number.isFinite(payload.count) && payload.count > 0) {
            return payload.count
        }
        return 400
    }

    /**
     * Removes the oldest lines from #logConsole until at most limit lines remain.
     *
     * @param {number} limit Maximum number of line elements to keep.
     * @returns {void}
     */
    function trimConsole(limit) {
        while (consoleEl.childElementCount > limit) {
            consoleEl.removeChild(consoleEl.firstChild)
        }
    }

    /**
     * Extracts the text lines from a /logs.json response. Prefers entries[].text and falls back
     * to the older lines[] array.
     *
     * @param {Object} payload /logs.json response.
     * @returns {string[]} Log lines, oldest first; empty when the payload has none.
     */
    function entriesToLines(payload) {
        if (Array.isArray(payload.entries) && payload.entries.length) {
            return payload.entries.map((entry) => entry.text || '')
        }
        return Array.isArray(payload.lines) ? payload.lines : []
    }

    /**
     * Schedules the next fetchLogs() call, replacing a pending one. Does nothing while the page
     * is hidden; the visibilitychange handler resumes polling.
     *
     * @param {number} [delay=2000] Delay in milliseconds.
     * @returns {void}
     */
    function scheduleNextFetch(delay = 2000) {
        if (document.hidden) {
            return
        }
        if (refreshHandle) {
            clearTimeout(refreshHandle)
        }
        refreshHandle = setTimeout(fetchLogs, delay)
    }

    /**
     * Shows a translated status message in #logStatus.
     *
     * @param {string} key Translation key; an empty key clears the status.
     * @param {Object<string, *>} [params={}] Placeholder values.
     * @param {boolean} [isError=false] True to add the 'error' class.
     * @returns {void}
     */
    function setStatus(key, params = {}, isError = false) {
        if (!statusEl) {
            return
        }
        statusEl.textContent = key ? translate(key, params) : ''
        statusEl.classList.toggle('error', !!isError)
    }

    /**
     * Replaces the console content with the given lines. Empty lines render as a non-breaking
     * space so they keep their height. Scrolls to the bottom when auto-scroll is on.
     *
     * @param {string[]} lines Log lines, oldest first.
     * @returns {void}
     */
    function render(lines) {
        const fragment = document.createDocumentFragment()
        lines.forEach((line) => {
            const div = document.createElement('div')
            div.className = 'log-line'
            div.textContent = line || ' '
            fragment.appendChild(div)
        })
        consoleEl.innerHTML = ''
        consoleEl.appendChild(fragment)
        if (autoScroll) {
            consoleEl.scrollTop = consoleEl.scrollHeight
        }
    }

    /**
     * Appends lines to the console, trims it to limit lines and scrolls to the bottom when
     * auto-scroll is on.
     *
     * @param {string[]} lines New log lines, oldest first.
     * @param {number} limit Maximum number of lines to keep.
     * @returns {void}
     */
    function append(lines, limit) {
        if (!lines.length) {
            return
        }
        const fragment = document.createDocumentFragment()
        lines.forEach((line) => {
            const div = document.createElement('div')
            div.className = 'log-line'
            div.textContent = line || ' '
            fragment.appendChild(div)
        })
        consoleEl.appendChild(fragment)
        trimConsole(limit)
        if (autoScroll) {
            consoleEl.scrollTop = consoleEl.scrollHeight
        }
    }

    /**
     * Fetches GET /logs.json (with ?after=<lastSeenId> after the first load) and renders or
     * appends the lines. A reset flag or the first load replaces the whole console. Only one
     * request runs at a time; the next poll is scheduled when it finishes.
     *
     * @returns {void}
     */
    function fetchLogs() {
        if (isFetching) {
            return
        }
        isFetching = true
        const url = lastSeenId > 0 ? `/logs.json?after=${encodeURIComponent(lastSeenId)}` : '/logs.json'
        fetch(url, { cache: 'no-store' })
            .then((resp) => {
                if (!resp.ok) {
                    throw new Error(`HTTP ${resp.status}`)
                }
                return resp.json()
            })
            .then((payload) => {
                const lines = entriesToLines(payload)
                if (payload.reset || lastSeenId === 0) {
                    render(lines)
                } else {
                    append(lines, lineCountLimit(payload))
                }
                if (Number.isFinite(payload.latest)) {
                    lastSeenId = payload.latest
                }
                const time = new Date().toLocaleTimeString()
                setStatus('T_LOG_STATUS_UPDATED', { time })
            })
            .catch((err) => {
                console.warn('Log fetch failed', err)
                setStatus('T_LOG_STATUS_ERROR', {}, true)
            })
            .finally(() => {
                isFetching = false
                scheduleNextFetch()
            })
    }

    if (autoScrollToggle) {
        autoScrollToggle.addEventListener('change', () => {
            autoScroll = !!autoScrollToggle.checked
            if (autoScroll) {
                consoleEl.scrollTop = consoleEl.scrollHeight
            }
        })
    }

    if (copyBtn) {
        copyBtn.addEventListener('click', () => {
            const lines = Array.from(consoleEl.querySelectorAll('.log-line')).map((el) => el.textContent || '')
            const payload = lines.join('\n')

            /**
             * Copies the console text through a temporary <textarea> and
             * document.execCommand('copy') for browsers without the async Clipboard API or
             * when it is refused (for example on plain-HTTP pages).
             *
             * @returns {void}
             */
            const copyFallback = () => {
                const textarea = document.createElement('textarea')
                textarea.value = payload
                document.body.appendChild(textarea)
                textarea.select()
                try {
                    document.execCommand('copy')
                    setStatus('T_LOG_STATUS_COPIED')
                } catch (err) {
                    console.warn('Clipboard copy failed', err)
                    setStatus('T_LOG_STATUS_COPY_FAILED', {}, true)
                } finally {
                    document.body.removeChild(textarea)
                }
            }
            if (navigator.clipboard && navigator.clipboard.writeText) {
                navigator.clipboard
                    .writeText(payload)
                    .then(() => setStatus('T_LOG_STATUS_COPIED'))
                    .catch((err) => {
                        console.warn('Clipboard copy failed', err)
                        copyFallback()
                    })
            } else {
                copyFallback()
            }
        })
    }

    if (clearBtn) {
        clearBtn.addEventListener('click', () => {
            consoleEl.innerHTML = ''
            lastSeenId = 0
            setStatus('T_LOG_STATUS_CLEARED')
        })
    }

    // Stop polling while the tab is hidden and fetch immediately when it becomes visible again.
    document.addEventListener('visibilitychange', () => {
        if (document.hidden) {
            if (refreshHandle) {
                clearTimeout(refreshHandle)
            }
            refreshHandle = null
        } else {
            fetchLogs()
        }
    })

    setStatus('T_LOG_STATUS_IDLE')
    fetchLogs()
})()
