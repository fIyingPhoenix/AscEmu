/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgEnabletaxi : public ManagedPacket
    {
    public:
        WoWGuid creatureGuid;

        CmsgEnabletaxi() : CmsgEnabletaxi(0)
        {
        }

        CmsgEnabletaxi(uint64_t creatureGuid) :
            ManagedPacket(CMSG_ENABLETAXI, 8),
            creatureGuid(creatureGuid)
        {
        }

        bool deserialise(WorldPacket& packet) override
        {
            if (packet.remaining() < expectedSize())
                return false;

            return internalDeserialise(packet);
        }

    protected:
        size_t expectedSize() const override
        {
            // 6.x and later: the packed 128 bit guid, two mask bytes at least
            return m_protocol.expansion >= WoW::Expansion::_WoD ? 2 : m_minimum_size;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.expansion >= WoW::Expansion::_WoD)
            {
                WoWGuid128 unit;
                packet >> unit;
                creatureGuid.init(WoWGuid::fromGuid128(unit));

                return true;
            }
            else if (m_protocol.isMop())
            {
                // the guid of the flight master, its bytes masked and in the order of this message
                WoWGuid unit;
                unit[7] = packet.readBit();
                unit[1] = packet.readBit();
                unit[0] = packet.readBit();
                unit[4] = packet.readBit();
                unit[2] = packet.readBit();
                unit[5] = packet.readBit();
                unit[6] = packet.readBit();
                unit[3] = packet.readBit();
                packet.readByteSeq(unit[0]);
                packet.readByteSeq(unit[3]);
                packet.readByteSeq(unit[7]);
                packet.readByteSeq(unit[5]);
                packet.readByteSeq(unit[2]);
                packet.readByteSeq(unit[6]);
                packet.readByteSeq(unit[4]);
                packet.readByteSeq(unit[1]);
                if (packet.hadReadFailure())
                    return false;

                creatureGuid.init(unit.getRawGuid());
                return true;
            }
            else if (m_protocol.expansion >= WoW::Expansion::_WotLK)
            {
                uint64_t unpackedGuid;
                packet >> unpackedGuid;
                creatureGuid.init(unpackedGuid);
                return true;
            }

            return false;
        }
    };
}
