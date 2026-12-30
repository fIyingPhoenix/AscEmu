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
    class CmsgMoveTimeSkipped : public ManagedPacket
    {
    public:
        WoWGuid guid;
        uint32_t timeSkipped;

        CmsgMoveTimeSkipped() :
            ManagedPacket(CMSG_MOVE_TIME_SKIPPED, 5),
            timeSkipped(0)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.expansion >= WoW::Expansion::_WoD)
            {
                // 6.x and later: the mover as a 128 bit guid
                WoWGuid128 moverGuid;
                packet >> moverGuid;
                guid = WoWGuid::fromGuid128(moverGuid);
            }
            else if (m_protocol.isMop())
            {
                // 5.x: the time comes first, the guid of the mover follows as bit mask and bytes
                packet >> timeSkipped;

                guid[5] = packet.readBit();
                guid[0] = packet.readBit();
                guid[7] = packet.readBit();
                guid[4] = packet.readBit();
                guid[1] = packet.readBit();
                guid[2] = packet.readBit();
                guid[6] = packet.readBit();
                guid[3] = packet.readBit();

                packet.readByteSeq(guid[7]);
                packet.readByteSeq(guid[2]);
                packet.readByteSeq(guid[0]);
                packet.readByteSeq(guid[6]);
                packet.readByteSeq(guid[1]);
                packet.readByteSeq(guid[5]);
                packet.readByteSeq(guid[3]);
                packet.readByteSeq(guid[4]);

                return !packet.hadReadFailure();
            }
            else if (m_protocol.isCata())
            {
                // 4.x: the time comes first, the guid of the mover follows as bit mask and bytes
                packet >> timeSkipped;

                guid[5] = packet.readBit();
                guid[1] = packet.readBit();
                guid[3] = packet.readBit();
                guid[7] = packet.readBit();
                guid[6] = packet.readBit();
                guid[0] = packet.readBit();
                guid[4] = packet.readBit();
                guid[2] = packet.readBit();

                packet.readByteSeq(guid[7]);
                packet.readByteSeq(guid[1]);
                packet.readByteSeq(guid[2]);
                packet.readByteSeq(guid[4]);
                packet.readByteSeq(guid[3]);
                packet.readByteSeq(guid[6]);
                packet.readByteSeq(guid[0]);
                packet.readByteSeq(guid[5]);

                return true;
            }
            else if (m_protocol.isWotlk())
            {
                // 3.x: the mover as a packed guid
                packet >> guid;
            }
            else if (m_protocol.isClassic() || m_protocol.isTbc())
            {
                // 1.x and 2.x: the mover as a full guid
                uint64_t unpackedGuid;
                packet >> unpackedGuid;
                guid.init(unpackedGuid);
            }
            else
            {
                return false;
            }

            packet >> timeSkipped;
            return true;
        }
    };
}
