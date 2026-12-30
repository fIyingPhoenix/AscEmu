/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace AscEmu::Packets
{
    /// The activities the receiver cannot list or search: a count, then activity and reason of each
    class SmsgLfgListUpdateBlacklist : public ManagedPacket
    {
    public:
        std::vector<PremadeGroup::BlacklistEntry> entries;

        SmsgLfgListUpdateBlacklist() : SmsgLfgListUpdateBlacklist(std::vector<PremadeGroup::BlacklistEntry>{})
        {
        }

        SmsgLfgListUpdateBlacklist(std::vector<PremadeGroup::BlacklistEntry> entries) :
            ManagedPacket(SMSG_LFG_LIST_UPDATE_BLACKLIST, 4),
            entries(std::move(entries))
        {
        }

    protected:
        size_t expectedSize() const override { return 4 + entries.size() * (4 + 4); }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasTicket(m_protocol))
                return false;

            packet << static_cast<uint32_t>(entries.size());
            for (const auto& entry : entries)
                packet << uint32_t(entry.activityId) << uint32_t(entry.reason);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
