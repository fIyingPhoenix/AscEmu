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
    /// 6.x and 7.x: the client asks whether it may challenge a player to a duel
    class CmsgCanDuel : public ManagedPacket
    {
    public:
        WoWGuid targetGuid;

        CmsgCanDuel() :
            ManagedPacket(CMSG_CAN_DUEL, 0)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& /*packet*/) override { return false; }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            // the player; 10.x and later add a flag for a duel to the death, which the server does not offer
            WoWGuid128 target;
            packet >> target;
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
                packet.readBit();
            targetGuid = WoWGuid::fromGuid128(target);
            return !packet.hadReadFailure();
        }
    };
}
