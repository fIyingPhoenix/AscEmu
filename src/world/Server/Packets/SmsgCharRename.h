/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Server/CharacterErrors.h"
#include <cstdint>
#include <string>

namespace AscEmu::Packets
{
    class SmsgCharRename : public ManagedPacket
    {
    public:
        size_t size;
        uint8_t result;
        uint64_t guid;
        utf8_string name;

        SmsgCharRename() : SmsgCharRename(0, 0, 0, "")
        {
        }

        SmsgCharRename(size_t size, uint8_t result, uint64_t guid, std::string name) :
            ManagedPacket(SMSG_CHAR_RENAME, size),
            size(size),
            result(result),
            guid(guid),
            name(name)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // result (four bytes from 11.x), guid flag, 6 bit name length, then the guid and the name; 12.x adds the length of a surname
                packet.setOpcode(SMSG_CHARACTER_RENAME_RESULT);
                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
                    packet << uint32_t(toClientCharacterErrorCode(result, m_protocol));
                else
                    packet << toClientCharacterErrorCode(result, m_protocol);
                packet.writeBit(true);
                packet.writeBits(static_cast<uint32_t>(name.length()), 6);
                if (m_protocol.isMidnight())
                    packet.writeBits(0, 9);
                packet.flushBits();
                packet << WoWGuid(guid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet.writeString(name);
                return true;
            }

            packet << toClientCharacterErrorCode(result, m_protocol) << guid << name;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
