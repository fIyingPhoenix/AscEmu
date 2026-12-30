/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Network/WorldPacket.hpp"

#include <cstdint>
#include <vector>

namespace AscEmu::Packets
{
    class SmsgLootMasterList : public ManagedPacket
    {
    public:
        std::vector<uint64_t> onlineGroupMembers;
        uint64_t lootObjectGuid = 0;

        SmsgLootMasterList() : SmsgLootMasterList({ 0 })
        {
        }

        SmsgLootMasterList(std::vector<uint64_t> onlineGroupMembers, uint64_t lootObjectGuid = 0) :
            ManagedPacket(SMSG_LOOT_MASTER_LIST, 0),
            onlineGroupMembers(onlineGroupMembers),
            lootObjectGuid(lootObjectGuid)
        {
        }

    protected:
        size_t expectedSize() const override { return 330; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // 7.x: the looted object, then the players the master looter can choose
                packet << WoWGuid(lootObjectGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << static_cast<uint32_t>(onlineGroupMembers.size());
                for (const auto memberGuid : onlineGroupMembers)
                    packet << WoWGuid(memberGuid).toGuid128(m_protocol.realmId, m_receiverMapId);

                return true;
            }

            if (m_protocol.expansion >= WoW::Expansion::_WoD)
                return false;

            if (m_protocol.expansion >= WoW::Expansion::_Vanilla)
            {
                packet << static_cast<uint8_t>(onlineGroupMembers.size());
                for (auto memberGuid : onlineGroupMembers)
                    packet << memberGuid;

                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override
        {
            return false;
        }
    };
}
