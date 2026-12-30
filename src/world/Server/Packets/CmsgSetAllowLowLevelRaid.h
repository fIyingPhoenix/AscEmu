/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgSetAllowLowLevelRaid : public ManagedPacket
    {
    public:
        uint8_t isAllowed;

        CmsgSetAllowLowLevelRaid() : CmsgSetAllowLowLevelRaid(0)
        {
        }

        CmsgSetAllowLowLevelRaid(uint8_t isAllowed) :
            ManagedPacket(CMSG_SET_ALLOW_LOW_LEVEL_RAID1, 1),
            isAllowed(isAllowed)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 3.x: whether the player may be in a raid below the level raids ask for
            if (!m_protocol.isWotlk())
                return false;

            packet >> isAllowed;
            return true;
        }
    };
}
