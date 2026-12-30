/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "WoWGuid.hpp"
#include <cstdint>

namespace AscEmu::Packets
{
    /// the roll for one item of a loot is over (6.x and 7.x clients close the roll window with it)
    class SmsgLootRollsComplete : public ManagedPacket
    {
    public:
        uint64_t lootObjectGuid;
        uint32_t slotId;

        SmsgLootRollsComplete() : SmsgLootRollsComplete(0, 0)
        {
        }

        SmsgLootRollsComplete(uint64_t lootObjectGuid, uint32_t slotId) :
            ManagedPacket(SMSG_LOOT_ROLLS_COMPLETE, 19),
            lootObjectGuid(lootObjectGuid),
            slotId(slotId)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isWoD() && !m_protocol.isLegion())
                return false;

            // the looted object and the loot list id, which is the slot plus one
            packet << WoWGuid(lootObjectGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
            packet << static_cast<uint8_t>(slotId + 1);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
