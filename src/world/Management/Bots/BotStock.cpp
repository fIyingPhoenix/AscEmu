/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotStock.hpp"

#include <algorithm>

namespace Bots
{
    StockList::Entry const* StockList::find(uint32_t item) const
    {
        const auto known = std::find_if(m_entries.begin(), m_entries.end(), [item](Entry const& entry) { return entry.item == item; });
        return known != m_entries.end() ? &*known : nullptr;
    }

    void StockList::want(uint32_t item, uint32_t count)
    {
        if (item == 0 || count == 0)
            return;

        count = std::min(count, MaxCount);
        if (Entry const* known = find(item); known != nullptr)
        {
            Entry& entry = m_entries[static_cast<size_t>(known - m_entries.data())];
            entry.wanted = std::max(entry.wanted, count);
            return;
        }

        m_entries.push_back({ item, count, 0 });
    }

    bool StockList::keep(uint32_t item, uint32_t count)
    {
        if (getOpen(item) == 0 || m_stacks >= MaxStacks)
            return false;

        Entry& entry = m_entries[static_cast<size_t>(find(item) - m_entries.data())];
        entry.kept += count;
        ++m_stacks;
        return true;
    }

    uint32_t StockList::getOpen(uint32_t item) const
    {
        Entry const* known = find(item);
        return known != nullptr && known->kept < known->wanted ? known->wanted - known->kept : 0;
    }
}
