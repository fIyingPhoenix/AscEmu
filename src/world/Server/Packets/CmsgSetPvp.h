/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgSetPvp : public ManagedPacket
    {
    public:
        bool isEnabled;

        CmsgSetPvp() : CmsgSetPvp(false)
        {
        }

        CmsgSetPvp(bool isEnabled) :
            ManagedPacket(CMSG_SET_PVP, 1),
            isEnabled(isEnabled)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!m_protocol.isMop() && !m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            // one byte holding the wanted state in its first bit
            isEnabled = packet.readBit();
            return true;
        }
    };
}
