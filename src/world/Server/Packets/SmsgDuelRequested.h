/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgDuelRequested : public ManagedPacket
    {
    public:
        uint64_t gameobjectGuid;
        uint64_t playerGuid;
        
        SmsgDuelRequested() : SmsgDuelRequested(0, 0)
        {
        }

        SmsgDuelRequested(uint64_t gameobjectGuid, uint64_t playerGuid) :
            ManagedPacket(SMSG_DUEL_REQUESTED, 16),
            gameobjectGuid(gameobjectGuid),
            playerGuid(playerGuid)
        {
        }

    protected:
        size_t expectedSize() const override { return 16; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // the duel flag, the challenger and the account of the challenger
                packet << WoWGuid(gameobjectGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << WoWGuid(playerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << WoWGuid128();
                return true;
            }

            packet << gameobjectGuid << playerGuid;

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
