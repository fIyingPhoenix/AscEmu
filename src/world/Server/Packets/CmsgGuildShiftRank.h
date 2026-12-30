/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgGuildShiftRank : public ManagedPacket
    {
    public:
        int32_t rankOrder;
        bool shiftUp;

        CmsgGuildShiftRank() : CmsgGuildShiftRank(0, false)
        {
        }

        CmsgGuildShiftRank(int32_t rankOrder, bool shiftUp) :
            ManagedPacket(CMSG_GUILD_SHIFT_RANK, 5),
            rankOrder(rankOrder),
            shiftUp(shiftUp)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
                return false;

            // the place of the rank in the list, then whether it moves toward the guild master
            packet >> rankOrder;
            shiftUp = packet.readBit();
            return !packet.hadReadFailure();
        }
    };
}
