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
            if (!m_protocol.isWoD() && !m_protocol.isLegion())
                return false;

            WoWGuid128 target;
            packet >> target;
            targetGuid = WoWGuid::fromGuid128(target);
            return !packet.hadReadFailure();
        }
    };
}
