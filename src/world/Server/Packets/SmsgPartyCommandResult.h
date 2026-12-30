/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>
#include <string>

namespace AscEmu::Packets
{
    class SmsgPartyCommandResult : public ManagedPacket
    {
    public:
        uint32_t unknown;
        std::string memberName;
        uint32_t error;
        uint32_t val;

        SmsgPartyCommandResult() : SmsgPartyCommandResult(0, "", 0, 0)
        {
        }

        SmsgPartyCommandResult(uint32_t unknown, std::string memberName, uint32_t error, uint32_t val = 0) :
            ManagedPacket(SMSG_PARTY_COMMAND_RESULT, 12),
            unknown(unknown),
            memberName(memberName),
            error(error),
            val(val)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMidnight())
            {
                // lengths of name and surname and the codes in bits, then the value of the result, a guid, the name and no surname
                const auto nameLength = static_cast<uint32_t>(memberName.size() > 63 ? 63 : memberName.size());
                packet.writeBits(nameLength, 6);
                packet.writeBits(0, 9);
                packet.writeBits(unknown, 4);
                packet.writeBits(error, 6);
                packet.flushBits();
                packet << val;
                packet << WoWGuid128();
                packet.append(reinterpret_cast<const uint8_t*>(memberName.data()), nameLength);
                return true;
            }

            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_TheWarWithin)))
            {
                // lengths and codes in bits, then the value of the result, a guid and the name
                const auto nameLength = static_cast<uint32_t>(memberName.size() > 511 ? 511 : memberName.size());
                packet.writeBits(nameLength, 9);
                packet.writeBits(unknown, 4);
                packet.writeBits(error, 6);
                packet.flushBits();
                packet << val;
                packet << WoWGuid128();
                packet.append(reinterpret_cast<const uint8_t*>(memberName.data()), nameLength);
                return true;
            }

            packet << unknown;
            if (memberName.empty())
                packet << uint8_t(0);
            else
                packet << memberName.c_str();

            packet << error;

            if (m_protocol.expansion >= WoW::Expansion::_WotLK)
            {
                packet << val;
            }

            if (m_protocol.expansion >= WoW::Expansion::_Cata)
            {
                packet << uint64_t(0);
            }
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
