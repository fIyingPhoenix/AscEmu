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
    class SmsgGroupSetLeader : public ManagedPacket
    {
    public:
        utf8_string name;

        SmsgGroupSetLeader() : SmsgGroupSetLeader("")
        {
        }

        SmsgGroupSetLeader(std::string name) :
            ManagedPacket(SMSG_GROUP_SET_LEADER, name.size() + 1),
            name(name)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                packet << name;
                return true;
            }
            else if (m_protocol.isMop() || m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // party index, then the name; its length takes 9 bits from 9.x and 6 before
                packet << uint8_t(0);
                packet.writeBits(uint8_t(name.size()), m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands) ? size_t(9) : size_t(6));
                packet.flushBits();
                packet.writeString(name);
                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
