/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <string>
#include <utility>

namespace AscEmu::Packets
{
    class SmsgRandomizeCharName : public ManagedPacket
    {
    public:
        bool isSuccess;
        std::string name;

        SmsgRandomizeCharName() : SmsgRandomizeCharName(false, "")
        {
        }

        SmsgRandomizeCharName(bool isSuccess, std::string name) :
            ManagedPacket(SMSG_RANDOMIZE_CHAR_NAME, 0),
            isSuccess(isSuccess),
            name(std::move(name))
        {
        }

    protected:
        size_t expectedSize() const override { return 1 + name.length(); }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isCata() && !m_protocol.isMop() && !m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            // the name length takes 7 bits in 4.x and 6 bits from 6.x; 12.x adds the length of a surname
            // 5.x leaves the first bit clear with a name
            packet.writeBit(m_protocol.isMop() ? false : isSuccess);
            packet.writeBits(static_cast<uint32_t>(name.length()), m_protocol.isCata() ? 7 : 6);
            if (m_protocol.isMidnight())
                packet.writeBits(0, 9);
            packet.flushBits();
            packet.writeString(name);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
