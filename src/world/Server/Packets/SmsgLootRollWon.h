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
    class SmsgLootRollWon : public ManagedPacket
    {
    public:
        uint64_t itemGuid;
        uint32_t slotId;
        uint32_t itemId;
        uint32_t randomSuffix;
        uint32_t randomPropertyId;
        uint64_t winnerGuid;
        uint32_t highestRoll;
        uint8_t highestType;

        SmsgLootRollWon() : SmsgLootRollWon(0, 0, 0, 0, 0, 0, 0, 0)
        {
        }

        SmsgLootRollWon(uint64_t itemGuid, uint32_t slotId, uint32_t itemId, uint32_t randomSuffix,
            uint32_t randomPropertyId, uint64_t winnerGuid, uint32_t highestRoll, uint8_t highestType) :
            ManagedPacket(SMSG_LOOT_ROLL_WON, 0),
            itemGuid(itemGuid),
            slotId(slotId),
            itemId(itemId),
            randomSuffix(randomSuffix),
            randomPropertyId(randomPropertyId),
            winnerGuid(winnerGuid),
            highestRoll(highestRoll),
            highestType(highestType)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return m_protocol.expansion < WoW::Expansion::_Cata ? 33 : 36;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
            {
                // 10.x and later: the encounter after the roll type. 12.x: the item before the winner
                const auto lootListId = static_cast<uint8_t>(slotId + 1);

                packet << WoWGuid(itemGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                if (m_protocol.isMidnight())
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, 0, 0);

                packet << WoWGuid(winnerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << static_cast<int32_t>(highestRoll) << highestType;
                packet << int32_t(0);                   // encounter
                if (!m_protocol.isMidnight())
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, 0, 0);

                packet.writeBit(false);                 // won for the main specialisation
                packet.flushBits();
                return true;
            }

            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                const auto randomProperties = static_cast<int32_t>(randomPropertyId);
                const auto propertySeed = static_cast<int32_t>(randomSuffix);
                const auto lootListId = static_cast<uint8_t>(slotId + 1);

                packet << WoWGuid(itemGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                if (m_protocol.isWoD())
                {
                    // 6.x: the item stands before the winner
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, randomProperties, propertySeed);
                    packet << WoWGuid(winnerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                    packet << static_cast<int32_t>(highestRoll) << highestType;
                }
                else
                {
                    packet << WoWGuid(winnerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                    packet << static_cast<int32_t>(highestRoll) << highestType;
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, randomProperties, propertySeed);
                    packet.writeBit(false);             // won for the main specialisation
                    packet.flushBits();
                }
                return true;
            }

            packet << itemGuid << slotId << itemId << randomSuffix << randomPropertyId << winnerGuid;

            if (m_protocol.expansion < WoW::Expansion::_Cata)
                packet << static_cast<uint8_t>(highestRoll);
            else
                packet << highestRoll;

            packet << highestType;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
