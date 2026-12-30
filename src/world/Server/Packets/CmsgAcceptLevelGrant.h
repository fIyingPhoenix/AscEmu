/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "WoWGuid.hpp"

namespace AscEmu::Packets
{
    class CmsgAcceptLevelGrant : public ManagedPacket
    {
    public:
        WoWGuid guid;

        CmsgAcceptLevelGrant() :
            ManagedPacket(CMSG_ACCEPT_LEVEL_GRANT, 1)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 2.4 and 3.x: the player who offered the level, as a packed guid
            if (!m_protocol.isTbc() && !m_protocol.isWotlk())
                return false;

            packet >> guid;
            return true;
        }
    };
}
