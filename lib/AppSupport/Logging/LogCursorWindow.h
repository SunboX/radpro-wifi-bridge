/*
 * SPDX-FileCopyrightText: 2026 André Fiedler
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace LogCursorWindow
{
/** Range of log entries to return for one web log poll. */
struct Selection
{
    size_t startIndex = 0;    ///< Index of the first entry to return.
    size_t returnedCount = 0; ///< Number of entries from startIndex.
    uint32_t oldestId = 0;    ///< ID of the oldest stored entry, 0 when empty.
    uint32_t latestId = 0;    ///< ID of the newest stored entry, 0 when empty.
    bool reset = false;       ///< true when entries after afterId were dropped; the client must start over.
};

/**
 * Selects the entries a client has not seen yet.
 *
 * @tparam Entry Type with a `uint32_t id` member; IDs ascend in the vector.
 * @param entries Stored entries, oldest first.
 * @param afterId Last ID the client has seen. 0 returns everything.
 * @return Selection; everything with reset set when afterId is older than the
 *         oldest stored entry by more than one (lines were lost in between).
 */
template <typename Entry>
Selection select(const std::vector<Entry> &entries, uint32_t afterId)
{
    Selection selection;
    if (entries.empty())
    {
        return selection;
    }

    selection.oldestId = entries.front().id;
    selection.latestId = entries.back().id;

    if (afterId == 0)
    {
        selection.returnedCount = entries.size();
        return selection;
    }

    if (afterId < selection.oldestId && (selection.oldestId - afterId) > 1)
    {
        selection.reset = true;
        selection.returnedCount = entries.size();
        return selection;
    }

    selection.startIndex = entries.size();
    for (size_t i = 0; i < entries.size(); ++i)
    {
        if (entries[i].id > afterId)
        {
            selection.startIndex = i;
            break;
        }
    }
    selection.returnedCount = entries.size() - selection.startIndex;
    return selection;
}
} // namespace LogCursorWindow
