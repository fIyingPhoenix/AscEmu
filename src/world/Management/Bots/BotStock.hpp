/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

//////////////////////////////////////////////////////////////////////////////////////////
// What a bot keeps for later: how many of which item, no matter who asks. The vendor, the
// auction house and the bank use the same list, so that the one does not sell what the other
// has kept. The rules only, without a world: they can be tested without a server.

namespace Bots
{
    class StockList
    {
    public:
        /// most of one item, and most stacks of all items: the bags must not fill up with it
        static constexpr uint32_t MaxCount = 60;
        static constexpr uint32_t MaxStacks = 6;

        /// The bot wants that many of it. For two recipes with the same material the larger need counts.
        void want(uint32_t item, uint32_t count);

        /// One stack in its bags. True: it is kept, and counts for what the bot wants of it.
        bool keep(uint32_t item, uint32_t count);

        /// what it wants of the item and has not counted yet
        [[nodiscard]] uint32_t getOpen(uint32_t item) const;
        [[nodiscard]] bool isEmpty() const { return m_entries.empty(); }

    private:
        struct Entry
        {
            uint32_t item = 0;
            uint32_t wanted = 0;
            uint32_t kept = 0;
        };

        [[nodiscard]] Entry const* find(uint32_t item) const;

        std::vector<Entry> m_entries;
        uint32_t m_stacks = 0;
    };
}
