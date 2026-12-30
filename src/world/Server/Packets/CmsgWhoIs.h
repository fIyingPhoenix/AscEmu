/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    class CmsgWhoIs : public ManagedPacket
    {
    public:
        std::string characterName;

        CmsgWhoIs() : CmsgWhoIs("")
        {
        }

        CmsgWhoIs(std::string characterName) :
            ManagedPacket(CMSG_WHOIS, 1),
            characterName(characterName)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_TheWarWithin)))
            {
                // 6 bit length, then the name
                const uint32_t nameLen = packet.readBits(6);
                characterName = packet.readString(nameLen);
                return !packet.hadReadFailure();
            }

            packet >> characterName;
            return true;
        }
    };
}
