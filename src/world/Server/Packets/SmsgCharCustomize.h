/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Server/CharacterErrors.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgCharCustomize : public ManagedPacket
    {
    public:
        uint8_t result;
        uint64_t guid = 0;
        CharCreate charStruct = CharCreate();

        SmsgCharCustomize() : SmsgCharCustomize(0)
        {
        }

        SmsgCharCustomize(uint8_t result, uint64_t guid = 0) :
            ManagedPacket(SMSG_CHAR_CUSTOMIZE, 1 + 18),
            result(result),
            guid(guid)
        {
        }

        SmsgCharCustomize(uint8_t result, uint64_t guid, CharCreate charStruct) :
            ManagedPacket(SMSG_CHAR_CUSTOMIZE, 9 + charStruct.name.size() + 1 + 7),
            result(result),
            guid(guid),
            charStruct(charStruct)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.expansion <= WoW::Expansion::_TBC)
                return false;

            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                const auto characterGuid = WoWGuid(guid).toGuid128(m_protocol.realmId, m_receiverMapId);

                // a failure has an own message with the result and the character
                if (result != 0)
                {
                    packet.setOpcode(SMSG_CHAR_CUSTOMIZE_FAILED);
                    packet << toClientCharacterErrorCode(result, m_protocol) << characterGuid;
                    return true;
                }

                packet << characterGuid << charStruct.gender << charStruct.skin << charStruct.hairColor
                    << charStruct.hairStyle << charStruct.facialHair << charStruct.face;

                // 7.x lists three more display choices, the server keeps none of them
                if (m_protocol.isLegion())
                    packet << uint8_t(0) << uint8_t(0) << uint8_t(0);

                packet.writeBits(charStruct.name.size(), 6);
                packet.flushBits();
                packet.writeString(charStruct.name);
                return true;
            }

            if (result != 0)
            {
                packet << toClientCharacterErrorCode(result, m_protocol);
            }
            else
            {
                packet << result << guid << charStruct.name << charStruct.gender << charStruct.skin <<
                    charStruct.face << charStruct.hairStyle << charStruct.hairColor << charStruct.facialHair;
            }
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
