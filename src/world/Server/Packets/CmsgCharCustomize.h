/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgCharCustomize : public ManagedPacket
    {
    public:
        WoWGuid guid;
        CharCreate createStruct;

        CmsgCharCustomize() : CmsgCharCustomize(0, CharCreate())
        {
        }

        CmsgCharCustomize(uint64_t guid, CharCreate createStruct) :
            ManagedPacket(CMSG_CHAR_CUSTOMIZE, 10),
            guid(guid),
            createStruct(createStruct)
        {
        }

        bool deserialise(WorldPacket& packet) override
        {
            // a packed 128 bit guid makes the packet shorter than the fixed minimum of the older layout
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
                return internalDeserialise(packet);
            return ManagedPacket::deserialise(packet);
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
            {
                WoWGuid128 characterGuid;
                packet >> characterGuid;
                guid = WoWGuid::fromGuid128(characterGuid);

                packet >> createStruct.gender >> createStruct.skin >> createStruct.hairColor >> createStruct.hairStyle
                    >> createStruct.facialHair >> createStruct.face;

                // three more display choices of 7.x, the server keeps none of them
                if ((m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
                    packet.readSkip(3);

                const uint32_t nameLength = packet.readBits(6);
                createStruct.name = packet.readString(nameLength);
                return !packet.hadReadFailure();
            }

            if (m_protocol.expansion >= WoW::Expansion::_WotLK)
            {
                packet >> guid >> createStruct.name >> createStruct.gender >> createStruct.skin >> createStruct.hairColor >>
                    createStruct.hairStyle >> createStruct.facialHair >> createStruct.face;

                return true;
            }

            return false;
        }
    };
}
