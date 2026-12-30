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
        uint8_t factionIndex;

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
            if (!m_protocol.isMop() && !m_protocol.isWoD() && !(m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Shadowlands)))
                return false;

            packet >> factionIndex;
            return true;
        }
    };
}
