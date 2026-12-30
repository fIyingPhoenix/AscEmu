/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "ItemInstanceHelpers.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgLootAllPassed : public ManagedPacket
    {
    public:
        uint64_t guid;
        uint32_t groupCount;
        uint32_t itemId;
        uint32_t randomSuffix;
        uint32_t randomPropertyId;
        uint32_t slotId;

        SmsgLootAllPassed() : SmsgLootAllPassed(0, 0, 0, 0, 0)
        {
        }

        SmsgLootAllPassed(uint64_t guid, uint32_t groupCount, uint32_t itemId, uint32_t randomSuffix, uint32_t randomPropertyId, uint32_t slotId = 0) :
            ManagedPacket(SMSG_LOOT_ALL_PASSED, 24),
            guid(guid),
            groupCount(groupCount),
            itemId(itemId),
            randomSuffix(randomSuffix),
            randomPropertyId(randomPropertyId),
            slotId(slotId)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
            {
                // 10.x and 11.x: the encounter before the item; 12.x: after it
                packet << WoWGuid(guid).toGuid128(m_protocol.realmId, m_receiverMapId);
                if (!m_protocol.isMidnight())
                    packet << int32_t(0);

                writeLootRollItem(packet, m_protocol, itemId, 1, static_cast<uint8_t>(slotId + 1), 0, 0);
                if (m_protocol.isMidnight())
                    packet << int32_t(0);
                return true;
            }

            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // the looted object and the item; the loot list id is the slot plus one
                packet << WoWGuid(guid).toGuid128(m_protocol.realmId, m_receiverMapId);
                writeLootRollItem(packet, m_protocol, itemId, 1, static_cast<uint8_t>(slotId + 1),
                    static_cast<int32_t>(randomPropertyId), static_cast<int32_t>(randomSuffix));
                return true;
            }

            if (m_protocol.expansion >= WoW::Expansion::_Vanilla)
            {
                packet << guid << groupCount << itemId << randomSuffix << randomPropertyId;

                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
