/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgRandomizeCharName : public ManagedPacket
    {
    public:
        uint8_t race = 0;
        uint8_t gender = 0;

        CmsgRandomizeCharName() : ManagedPacket(CMSG_RANDOMIZE_CHAR_NAME, 1 + 1)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMop())
            {
                // 5.x names the gender first
                packet >> gender >> race;
                return !packet.hadReadFailure();
            }

            if (!m_protocol.isCata() && !m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            packet >> race >> gender;
            return true;
        }
    };
}
