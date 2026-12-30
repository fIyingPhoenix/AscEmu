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
    class CmsgRequestInspectRatedBgStats : public ManagedPacket
    {
    public:
        WoWGuid guid;

        CmsgRequestInspectRatedBgStats() :
            ManagedPacket(CMSG_REQUEST_INSPECT_RATED_BG_STATS, 1)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!m_protocol.isCata())
                return false;

            guid[1] = packet.readBit();
            guid[4] = packet.readBit();
            guid[6] = packet.readBit();
            guid[5] = packet.readBit();
            guid[0] = packet.readBit();
            guid[2] = packet.readBit();
            guid[7] = packet.readBit();
            guid[3] = packet.readBit();

            packet.readByteSeq(guid[4]);
            packet.readByteSeq(guid[7]);
            packet.readByteSeq(guid[2]);
            packet.readByteSeq(guid[5]);
            packet.readByteSeq(guid[6]);
            packet.readByteSeq(guid[3]);
            packet.readByteSeq(guid[0]);
            packet.readByteSeq(guid[1]);
            return true;
        }
    };
}
