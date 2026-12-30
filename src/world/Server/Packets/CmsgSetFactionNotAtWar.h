/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgSetFactionNotAtWar : public ManagedPacket
    {
    public:
        uint16_t factionIndex;

        CmsgSetFactionNotAtWar() : CmsgSetFactionNotAtWar(0)
        {
        }

        CmsgSetFactionNotAtWar(uint8_t factionIndex) :
            ManagedPacket(CMSG_SET_FACTION_NOT_AT_WAR, 1),
            factionIndex(factionIndex)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
            {
                // 10.x and later: the faction index takes 16 bits
                packet >> factionIndex;
                return !packet.hadReadFailure();
            }

            if (!m_protocol.isMop() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
                return false;

            uint8_t shortIndex = 0;
            packet >> shortIndex;
            factionIndex = shortIndex;
            return true;
        }
    };
}
