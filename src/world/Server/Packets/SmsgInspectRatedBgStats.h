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
    class SmsgInspectRatedBgStats : public ManagedPacket
    {
    public:
        WoWGuid guid;
        int32_t rating;
        int32_t won;
        int32_t played;

        SmsgInspectRatedBgStats() : SmsgInspectRatedBgStats(0, 0, 0, 0)
        {
        }

        SmsgInspectRatedBgStats(uint64_t guid, int32_t rating, int32_t won, int32_t played) :
            ManagedPacket(SMSG_INSPECT_RATED_BG_STATS, 1 + 8 + 4 * 3),
            guid(guid),
            rating(rating),
            won(won),
            played(played)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isCata())
                return false;

            packet.writeBit(guid[6]);
            packet.writeBit(guid[4]);
            packet.writeBit(guid[5]);
            packet.writeBit(guid[1]);
            packet.writeBit(guid[2]);
            packet.writeBit(guid[7]);
            packet.writeBit(guid[0]);
            packet.writeBit(guid[3]);
            packet.flushBits();

            packet.writeByteSeq(guid[4]);
            packet << rating;
            packet.writeByteSeq(guid[1]);
            packet.writeByteSeq(guid[7]);
            packet.writeByteSeq(guid[3]);
            packet.writeByteSeq(guid[6]);
            packet << won;
            packet << played;
            packet.writeByteSeq(guid[2]);
            packet.writeByteSeq(guid[5]);
            packet.writeByteSeq(guid[0]);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
