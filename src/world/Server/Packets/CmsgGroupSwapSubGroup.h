/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "WoWGuid.hpp"

#include <string>

namespace AscEmu::Packets
{
    /// two raid members change places
    class CmsgGroupSwapSubGroup : public ManagedPacket
    {
    public:
        std::string firstName;
        std::string secondName;

        /// 6.x and later name the two members by guid
        WoWGuid firstGuid;
        WoWGuid secondGuid;
        bool byGuid = false;

        CmsgGroupSwapSubGroup() :
            ManagedPacket(CMSG_GROUP_SWAP_SUB_GROUP, 2)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // 6.x to 9.x: the party index first; later a flag for it first and the index last.
                // Between them the two members that change places
                WoWGuid128 first;
                WoWGuid128 second;
                bool hasPartyIndex = false;
                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
                    hasPartyIndex = packet.readBit();
                else
                    packet.readSkip<uint8_t>();

                packet >> first >> second;
                if (hasPartyIndex)
                    packet.readSkip<uint8_t>();

                firstGuid = WoWGuid::fromGuid128(first);
                secondGuid = WoWGuid::fromGuid128(second);
                byGuid = true;
                return !packet.hadReadFailure();
            }

            // 1.x to 4.x: the names of the two members that change places
            if (m_protocol.expansion > WoW::Expansion::_Cata)
                return false;

            packet >> firstName >> secondName;
            return !packet.hadReadFailure();
        }
    };
}
