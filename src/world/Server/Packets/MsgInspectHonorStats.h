/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class MsgInspectHonorStats : public ManagedPacket
    {
    public:
        WoWGuid guid;
        uint8_t honnorCurrency;
        uint32_t kills;
        uint32_t todayContrib;
        uint32_t yesterdayContrib;
        uint32_t lifetimeHonorKills;
        uint8_t classicHighestRank = 0; // 1.x

        MsgInspectHonorStats() : MsgInspectHonorStats(0, 0, 0, 0, 0, 0)
        {
        }

        MsgInspectHonorStats(uint64_t guid, uint8_t honnorCurrency, uint32_t kills, uint32_t todayContrib, uint32_t yesterdayContrib, uint32_t lifetimeHonorKills) :
            ManagedPacket(MSG_INSPECT_HONOR_STATS, 8),
            guid(guid),
            honnorCurrency(honnorCurrency),
            kills(kills),
            todayContrib(todayContrib),
            yesterdayContrib(yesterdayContrib),
            lifetimeHonorKills(lifetimeHonorKills)
        {
        }

        bool deserialise(WorldPacket& packet) override
        {
            // 4.x and 5.x: bit mask and only the non-zero guid bytes
            const size_t minimumSize = (m_protocol.isCata() || m_protocol.isMop()) ? size_t(1) : m_minimum_size;
            if (packet.remaining() < minimumSize)
                return false;

            return internalDeserialise(packet);
        }

    protected:
        size_t expectedSize() const override
        {
            if (m_protocol.isClassic())
                return static_cast<size_t>(8 + 1 + 8 * 2 + 6 * 4 + 1);
            if (m_protocol.expansion < WoW::Expansion::_Cata)
                return static_cast<size_t>(8 + 1 + 4 + 4 + 4 + 4);
            return static_cast<size_t>(8 + 1 + 4 + 4);
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isClassic())
            {
                // highest rank, then honorable and dishonorable kills of today, yesterday, last and this week
                packet << guid.getRawGuid() << classicHighestRank;
                packet << uint16_t(kills & 0xFFFF) << uint16_t(0);
                packet << uint16_t(kills >> 16) << uint16_t(0);
                packet << uint16_t(0) << uint16_t(0);
                packet << uint16_t(0) << uint16_t(0);
                // kills of the whole life, honor of yesterday, last and this week, place of last week, progress to the next rank
                packet << lifetimeHonorKills << uint32_t(0);
                packet << yesterdayContrib << uint32_t(0) << uint32_t(0);
                packet << uint32_t(0) << uint8_t(0);
                return true;
            }

            if (m_protocol.isCata())
            {
                // 4.x: own server opcode, kills of today and yesterday as 16 bit values
                packet.setOpcode(SMSG_INSPECT_HONOR_STATS);

                packet.writeBit(guid[4]);
                packet.writeBit(guid[3]);
                packet.writeBit(guid[6]);
                packet.writeBit(guid[2]);
                packet.writeBit(guid[5]);
                packet.writeBit(guid[0]);
                packet.writeBit(guid[7]);
                packet.writeBit(guid[1]);
                packet.flushBits();

                packet << uint8_t(0);                               // highest lifetime rank
                packet << static_cast<uint16_t>(kills >> 16);       // yesterday
                packet << static_cast<uint16_t>(kills & 0xFFFF);    // today
                packet.writeByteSeq(guid[2]);
                packet.writeByteSeq(guid[0]);
                packet.writeByteSeq(guid[6]);
                packet.writeByteSeq(guid[3]);
                packet.writeByteSeq(guid[4]);
                packet.writeByteSeq(guid[1]);
                packet.writeByteSeq(guid[5]);
                packet << lifetimeHonorKills;
                packet.writeByteSeq(guid[7]);
                return true;
            }

            if (m_protocol.isMop())
            {
                // lifetime kills, kills of yesterday and today, highest rank, bit packed guid
                packet.setOpcode(SMSG_INSPECT_HONOR_STATS);
                packet << uint32_t(lifetimeHonorKills);
                packet << uint16_t(kills >> 16);
                packet << uint16_t(kills & 0xFFFF);
                packet << uint8_t(0);

                packet.writeBit(guid[2]);
                packet.writeBit(guid[1]);
                packet.writeBit(guid[6]);
                packet.writeBit(guid[4]);
                packet.writeBit(guid[5]);
                packet.writeBit(guid[3]);
                packet.writeBit(guid[7]);
                packet.writeBit(guid[0]);

                packet.flushBits();

                packet.writeByteSeq(guid[1]);
                packet.writeByteSeq(guid[3]);
                packet.writeByteSeq(guid[6]);
                packet.writeByteSeq(guid[7]);
                packet.writeByteSeq(guid[2]);
                packet.writeByteSeq(guid[4]);
                packet.writeByteSeq(guid[5]);
                packet.writeByteSeq(guid[0]);
                return true;
            }

            packet << guid << honnorCurrency;
            if (!m_protocol.isClassic())
            {
                packet << kills;
                if (m_protocol.expansion < WoW::Expansion::_Cata)
                {
                    packet << todayContrib;
                    packet << yesterdayContrib;
                }
            }
            packet << lifetimeHonorKills;
            return true;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isCata())
            {
                guid[1] = packet.readBit();
                guid[5] = packet.readBit();
                guid[7] = packet.readBit();
                guid[3] = packet.readBit();
                guid[2] = packet.readBit();
                guid[4] = packet.readBit();
                guid[0] = packet.readBit();
                guid[6] = packet.readBit();

                packet.readByteSeq(guid[4]);
                packet.readByteSeq(guid[7]);
                packet.readByteSeq(guid[0]);
                packet.readByteSeq(guid[5]);
                packet.readByteSeq(guid[1]);
                packet.readByteSeq(guid[6]);
                packet.readByteSeq(guid[2]);
                packet.readByteSeq(guid[3]);
                return true;
            }

            if (m_protocol.isMop())
            {
                guid[4] = packet.readBit();
                guid[3] = packet.readBit();
                guid[6] = packet.readBit();
                guid[1] = packet.readBit();
                guid[0] = packet.readBit();
                guid[2] = packet.readBit();
                guid[5] = packet.readBit();
                guid[7] = packet.readBit();

                packet.readByteSeq(guid[0]);
                packet.readByteSeq(guid[5]);
                packet.readByteSeq(guid[1]);
                packet.readByteSeq(guid[4]);
                packet.readByteSeq(guid[2]);
                packet.readByteSeq(guid[6]);
                packet.readByteSeq(guid[7]);
                packet.readByteSeq(guid[3]);
                return true;
            }

            uint64_t unpackedGuid;
            packet >> unpackedGuid;
            guid.init(unpackedGuid);
            return true;
        }
    };
}
