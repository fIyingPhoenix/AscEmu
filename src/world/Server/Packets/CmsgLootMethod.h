/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgLootMethod : public ManagedPacket
    {
    public:
        uint32_t method;
        WoWGuid guid;
        uint32_t threshold;

        CmsgLootMethod() : CmsgLootMethod(0, 0, 0)
        {
        }

        CmsgLootMethod(uint32_t method, uint64_t guid, uint32_t threshold) :
            ManagedPacket(CMSG_LOOT_METHOD, 16),
            method(method),
            guid(guid),
            threshold(threshold)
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
            if (m_protocol.expansion <= WoW::Expansion::_Cata)
                return m_minimum_size;
            else if (m_protocol.isMop())
                return 7; // uint8 party index + uint8 method + uint32 threshold + packed guid mask byte
            return 0;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
            {
                // a flag for the party index, method, master looter, threshold, the index when flagged
                uint8_t methodByte = 0;
                WoWGuid128 masterGuid;
                const bool hasPartyIndex = packet.readBit();
                packet >> methodByte >> masterGuid >> threshold;
                if (hasPartyIndex)
                    packet.readSkip<uint8_t>();
                method = methodByte;
                guid = WoWGuid::fromGuid128(masterGuid);
                return !packet.hadReadFailure();
            }

            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Shadowlands)))
            {
                // party index, method, master looter and threshold
                uint8_t methodByte = 0;
                WoWGuid128 masterGuid;
                packet.readSkip<uint8_t>();
                packet >> methodByte >> masterGuid >> threshold;
                method = methodByte;
                guid = WoWGuid::fromGuid128(masterGuid);
                return !packet.hadReadFailure();
            }

            if (m_protocol.isMop())
            {
                packet.readSkip<uint8_t>();

                uint8_t methodByte = 0;
                packet >> methodByte;
                method = methodByte;

                packet >> threshold;

                guid[7] = packet.readBit();
                guid[1] = packet.readBit();
                guid[2] = packet.readBit();
                guid[0] = packet.readBit();
                guid[4] = packet.readBit();
                guid[5] = packet.readBit();
                guid[6] = packet.readBit();
                guid[3] = packet.readBit();

                packet.readByteSeq(guid[7]);
                packet.readByteSeq(guid[1]);
                packet.readByteSeq(guid[3]);
                packet.readByteSeq(guid[4]);
                packet.readByteSeq(guid[6]);
                packet.readByteSeq(guid[5]);
                packet.readByteSeq(guid[0]);
                packet.readByteSeq(guid[2]);

                return true;
            }
            else if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                uint64_t unpackedGuid;
                packet >> method >> unpackedGuid >> threshold;
                guid.init(unpackedGuid);

                return true;
            }

            return false;
        }
    };
}
