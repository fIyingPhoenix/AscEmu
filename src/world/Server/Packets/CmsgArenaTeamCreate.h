/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>
#include <string>

namespace AscEmu::Packets
{
    /// 4.x: the arena team is made in the client's own frame, without a charter
    class CmsgArenaTeamCreate : public ManagedPacket
    {
    public:
        uint32_t slot = 0;
        uint32_t iconColor = 0;
        uint32_t borderColor = 0;
        uint32_t border = 0;
        uint32_t background = 0;
        uint32_t icon = 0;
        std::string name;

        CmsgArenaTeamCreate() :
            ManagedPacket(CMSG_ARENA_TEAM_CREATE, 4 * 6 + 1)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!m_protocol.isCata())
                return false;

            packet >> slot >> iconColor >> borderColor >> border >> background >> icon;

            const uint32_t length = packet.readBits(8);
            if (packet.remaining() < length)
                return false;

            name = packet.readString(length);
            return true;
        }
    };
}
