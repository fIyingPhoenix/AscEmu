/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgLootMasterGive : public ManagedPacket
    {
    public:
        WoWGuid creatureGuid;
        WoWGuid playerGuid;
        uint8_t slot;

        CmsgLootMasterGive() : CmsgLootMasterGive(0, 0, 0)
        {
        }

        CmsgLootMasterGive(uint64_t creatureGuid, uint64_t playerGuid, uint8_t slot) :
            ManagedPacket(CMSG_LOOT_MASTER_GIVE, 0),
            creatureGuid(creatureGuid),
            playerGuid(playerGuid),
            slot(slot)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // 7.x and later: count, receiver, then the looted object and the loot list id (slot plus one) of every item.
                // The loot window of this server holds one object, the first entry names the item.
                uint32_t count = 0;
                WoWGuid128 target;
                packet >> count >> target;
                if (count == 0 || count > 100)
                    return false;

                playerGuid = WoWGuid::fromGuid128(target);
                for (uint32_t i = 0; i < count && !packet.hadReadFailure(); ++i)
                {
                    WoWGuid128 lootObject;
                    uint8_t lootListId = 0;
                    packet >> lootObject >> lootListId;
                    if (i != 0)
                        continue;

                    if (lootListId == 0)
                        return false;

                    creatureGuid = WoWGuid::fromGuid128(lootObject);
                    slot = static_cast<uint8_t>(lootListId - 1);
                }
                return !packet.hadReadFailure();
            }

            if (m_protocol.expansion >= WoW::Expansion::_WoD)
                return false;

            if (m_protocol.expansion >= WoW::Expansion::_Vanilla)
            {
                uint64_t unpackedCreatureGuid;
                uint64_t unpackedPlayerGuid;

                packet >> unpackedCreatureGuid >> slot >> unpackedPlayerGuid;

                creatureGuid = WoWGuid(unpackedCreatureGuid);
                playerGuid = WoWGuid(unpackedPlayerGuid);

                return true;
            }

            return false;
        }
    };
}
