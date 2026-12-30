/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgPetRename : public ManagedPacket
    {
    public:
        WoWGuid guid;
        std::string name;
        uint32_t petNumber = 0;      //Mop - identifies the pet instead of guid

        CmsgPetRename() : CmsgPetRename(0, "")
        {
        }

        CmsgPetRename(uint64_t guid, std::string name) :
            ManagedPacket(CMSG_PET_RENAME, 8),
            guid(guid),
            name(name)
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
                return 5; // uint32 petNumber + 1 byte holding the name/declined-names flags
            return 0;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // pet and pet number; 6.x: name length as a byte, then the flag of the declined names;
                // 7.x and later: 8 bit name length and the flag; the declined names come before the name
                WoWGuid128 petGuid;
                packet >> petGuid >> petNumber;

                uint32_t nameLength = 0;
                if (m_protocol.isWoD())
                {
                    uint8_t length = 0;
                    packet >> length;
                    nameLength = length;
                }
                else
                {
                    nameLength = packet.readBits(8);
                }

                if (packet.readBit())
                {
                    uint32_t declinedNameLength[5] = {};
                    for (uint8_t i = 0; i < 5; ++i)
                        declinedNameLength[i] = packet.readBits(7);

                    for (uint8_t i = 0; i < 5; ++i)
                        packet.readString(declinedNameLength[i]);
                }

                name = packet.readString(nameLength);
                guid = WoWGuid::fromGuid128(petGuid);
                return !packet.hadReadFailure();
            }

            if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                uint64_t unpacked_guid;
                packet >> unpacked_guid >> name;
                guid.init(unpacked_guid);
                return true;
            }
            else if (m_protocol.isMop())
            {
                packet >> petNumber;

                const bool hasName = !packet.readBit();
                const bool hasDeclinedNames = packet.readBit();

                uint32_t declinedNameLength[5] = {};
                if (hasDeclinedNames)
                {
                    for (uint8_t i = 0; i < 5; ++i)
                        declinedNameLength[i] = static_cast<uint32_t>(packet.readBits(7));
                }

                uint32_t nameLength = 0;
                if (hasName)
                    nameLength = static_cast<uint32_t>(packet.readBits(8));

                if (hasName)
                    name = packet.readString(nameLength);

                // declined (grammatical case) name forms are not supported - consumed only for wire alignment
                if (hasDeclinedNames)
                {
                    for (uint8_t i = 0; i < 5; ++i)
                        packet.readString(declinedNameLength[i]);
                }

                return true;
            }

            return false;
        }
    };
}
