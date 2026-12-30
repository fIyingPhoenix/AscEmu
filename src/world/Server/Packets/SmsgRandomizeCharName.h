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
            if (!m_protocol.isCata() && !m_protocol.isWoD() && !m_protocol.isLegion())
                return false;

            // the name length takes 7 bits in 4.x and 6 bits in 6.x and 7.x
            packet.writeBit(isSuccess);
            packet.writeBits(static_cast<uint32_t>(name.length()), m_protocol.isCata() ? 7 : 6);
            packet.flushBits();
            packet.writeString(name);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
