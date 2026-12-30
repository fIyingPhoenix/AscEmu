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
    class CmsgCorpseMapPositionQuery : public ManagedPacket
    {
    public:
        // 3.x and 4.x
        uint32_t transportLowGuid;
        // 5.x
        WoWGuid corpseGuid;

        CmsgCorpseMapPositionQuery() :
            ManagedPacket(CMSG_CORPSE_MAP_POSITION_QUERY, 1),
            transportLowGuid(0)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMop())
            {
                corpseGuid[7] = packet.readBit();
                corpseGuid[6] = packet.readBit();
                corpseGuid[3] = packet.readBit();
                corpseGuid[0] = packet.readBit();
                corpseGuid[4] = packet.readBit();
                corpseGuid[1] = packet.readBit();
                corpseGuid[5] = packet.readBit();
                corpseGuid[2] = packet.readBit();

                packet.readByteSeq(corpseGuid[1]);
                packet.readByteSeq(corpseGuid[6]);
                packet.readByteSeq(corpseGuid[0]);
                packet.readByteSeq(corpseGuid[5]);
                packet.readByteSeq(corpseGuid[3]);
                packet.readByteSeq(corpseGuid[2]);
                packet.readByteSeq(corpseGuid[4]);
                packet.readByteSeq(corpseGuid[7]);
                return true;
            }

            // 3.x and 4.x: the transport the corpse lies on
            if ((!m_protocol.isWotlk() && !m_protocol.isCata()) || packet.remaining() < 4)
                return false;

            packet >> transportLowGuid;
            return true;
        }
    };
}
