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
    class CmsgCancelModSpeedNoControlAuras : public ManagedPacket
    {
    public:
        WoWGuid targetGuid;

        CmsgCancelModSpeedNoControlAuras() : CmsgCancelModSpeedNoControlAuras(0)
        {
        }

        CmsgCancelModSpeedNoControlAuras(uint64_t targetGuid) :
            ManagedPacket(CMSG_CANCEL_MOD_SPEED_NO_CONTROL_AURAS, 16),
            targetGuid(targetGuid)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // the layout is known from 9.x on: the unit the client moves
            if (!m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
                return false;

            WoWGuid128 target;
            packet >> target;
            if (packet.hadReadFailure())
                return false;

            targetGuid.init(WoWGuid::fromGuid128(target).getRawGuid());
            return true;
        }
    };
}
