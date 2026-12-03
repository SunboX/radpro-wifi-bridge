// SPDX-FileCopyrightText: 2026 André Fiedler
//
// SPDX-License-Identifier: GPL-3.0-or-later

;(function () {
    /**
     * Looks up a DOM element by id.
     *
     * @param {string} id Element id.
     * @returns {HTMLElement|null} The element, or null when it is absent.
     */
    const getEl = (id) => document.getElementById(id)

    // Restore flow: read the chosen JSON backup in the browser, copy it into the hidden
    // #configJsonField and submit #restoreForm (POST /backup/restore with the CSRF field).
    document.addEventListener('DOMContentLoaded', () => {
        const fileInput = getEl('restoreFile')
        const hiddenField = getEl('configJsonField')
        const clientMsg = getEl('restoreClientMessage')
        const form = getEl('restoreForm')
        const submitBtn = getEl('restoreSubmit')

        if (!fileInput || !hiddenField || !clientMsg || !form || !submitBtn) {
            return
        }

        submitBtn.addEventListener('click', async () => {
            clientMsg.textContent = ''
            clientMsg.classList.remove('error')
            if (!fileInput.files.length) {
                clientMsg.textContent = portalTranslate('T_MSG_CHOOSE_FILE')
                clientMsg.classList.add('error')
                return
            }
            try {
                const text = await fileInput.files[0].text()
                hiddenField.value = text
                form.submit()
            } catch (err) {
                clientMsg.textContent = portalTranslate('T_MSG_READ_ERROR', { error: err.message })
                clientMsg.classList.add('error')
            }
        })
    })
})()
