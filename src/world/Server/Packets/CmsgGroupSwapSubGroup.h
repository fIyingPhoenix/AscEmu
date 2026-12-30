/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <string>

namespace AscEmu::Packets
{
    /// two raid members change places
    class CmsgGroupSwapSubGroup : public ManagedPacket
    {
    public:
        std::string firstName;
        std::string secondName;

        CmsgGroupSwapSubGroup() :
            ManagedPacket(CMSG_GROUP_SWAP_SUB_GROUP, 2)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 1.x to 4.x: the names of the two members that change places
            if (m_protocol.expansion > WoW::Expansion::_Cata)
                return false;

            packet >> firstName >> secondName;
            return !packet.hadReadFailure();
        }
    };
}
