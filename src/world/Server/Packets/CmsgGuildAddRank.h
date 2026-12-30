/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgGuildAddRank : public ManagedPacket
    {
    public:
        std::string name;

        CmsgGuildAddRank() : CmsgGuildAddRank("")
        {
        }

        CmsgGuildAddRank(std::string name) :
            ManagedPacket(CMSG_GUILD_ADD_RANK, 1),
            name(name)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion() || m_protocol.isBfA() || m_protocol.isShadowlands() || m_protocol.isDragonflight() || m_protocol.isTheWarWithinOrLater())
            {
                packet.resetBitPos();
                const uint32_t length = packet.readBits(7);
                packet.readSkip<int32_t>();         // rank order
                name = packet.readString(length);
                return true;
            }

            if (m_protocol.expansion < WoW::Expansion::_Cata)
            {
                packet >> name;
                return true;
            }
            else if (m_protocol.isMop())
            {
                // 5.x: the position of the new rank comes first, the server appends the rank
                if (packet.remaining() < sizeof(uint32_t) + 1)
                    return false;

                packet.readSkip<uint32_t>();
                const uint32_t length = packet.readBits(7);
                name = packet.readString(length);
                return true;
            }
            else if (m_protocol.expansion >= WoW::Expansion::_Cata)
            {
                const uint32_t length = packet.readBits(7);
                name = packet.readString(length);
                return true;
            }

            return false;
        }
    };
}
