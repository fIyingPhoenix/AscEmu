/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgSetFactionInactive : public ManagedPacket
    {
    public:
        uint32_t id;
        uint8_t state;

        CmsgSetFactionInactive() : CmsgSetFactionInactive(0, 0)
        {
        }

        CmsgSetFactionInactive(uint32_t id, uint8_t state) :
            ManagedPacket(CMSG_SET_FACTION_INACTIVE, 5),
            id(id),
            state(state)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // index of the faction, then the state as one bit
                packet >> id;
                state = packet.readBit() ? 1 : 0;
                return !packet.hadReadFailure();
            }

            if (m_protocol.expansion >= WoW::Expansion::_Vanilla)
            {
                packet >> id >> state;
                return true;
            }

            return false;
        }
    };
}
