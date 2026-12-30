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
    class SmsgLootRoll : public ManagedPacket
    {
    public:
        uint64_t itemGuid;
        uint32_t slotId;
        uint64_t playerGuid;
        uint32_t itemId;
        uint32_t randomSuffix;
        uint32_t randomPropertyId;
        uint32_t rollNumber;
        uint8_t rollType;
        uint8_t autoPass;

        SmsgLootRoll() : SmsgLootRoll(0, 0, 0, 0, 0, 0, 0, 0, 0)
        {
        }

        SmsgLootRoll(uint64_t itemGuid, uint32_t slotId, uint64_t playerGuid, uint32_t itemId,
            uint32_t randomSuffix, uint32_t randomPropertyId, uint32_t rollNumber,
            uint8_t rollType, uint8_t autoPass = 0) :
            ManagedPacket(SMSG_LOOT_ROLL, 0),
            itemGuid(itemGuid),
            slotId(slotId),
            playerGuid(playerGuid),
            itemId(itemId),
            randomSuffix(randomSuffix),
            randomPropertyId(randomPropertyId),
            rollNumber(rollNumber),
            rollType(rollType),
            autoPass(autoPass)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return m_protocol.expansion < WoW::Expansion::_Cata ? 35 : 38;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
            {
                // 10.x and later: the encounter after the roll type and a second flag at the end. 12.x: the item before the roll
                const auto lootListId = static_cast<uint8_t>(slotId + 1);

                packet << WoWGuid(itemGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << WoWGuid(playerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                if (m_protocol.isMidnight())
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, 0, 0);

                packet << static_cast<int32_t>(rollNumber) << rollType;
                packet << int32_t(0);                   // encounter
                if (!m_protocol.isMidnight())
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, 0, 0);

                packet.writeBit(autoPass != 0);
                packet.writeBit(false);                 // for the second specialisation
                packet.flushBits();
                return true;
            }

            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                const auto randomProperties = static_cast<int32_t>(randomPropertyId);
                const auto propertySeed = static_cast<int32_t>(randomSuffix);
                const auto lootListId = static_cast<uint8_t>(slotId + 1);

                packet << WoWGuid(itemGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << WoWGuid(playerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                if (m_protocol.isWoD())
                {
                    // 6.x: the item stands before the roll
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, randomProperties, propertySeed);
                    packet << static_cast<int32_t>(rollNumber) << rollType;
                }
                else
                {
                    packet << static_cast<int32_t>(rollNumber) << rollType;
                    writeLootRollItem(packet, m_protocol, itemId, 1, lootListId, randomProperties, propertySeed);
                }
                packet.writeBit(autoPass != 0);
                packet.flushBits();
                return true;
            }

            packet << itemGuid << slotId << playerGuid << itemId << randomSuffix << randomPropertyId;

            if (m_protocol.expansion < WoW::Expansion::_Cata)
                packet << static_cast<uint8_t>(rollNumber);
            else
                packet << rollNumber;

            packet << rollType << autoPass;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
