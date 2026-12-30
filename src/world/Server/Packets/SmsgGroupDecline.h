/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <string>

namespace AscEmu::Packets
{
    class SmsgGroupDecline : public ManagedPacket
    {
    public:
        std::string name;

        SmsgGroupDecline(std::string name) :
            ManagedPacket(SMSG_GROUP_DECLINE, 0),
            name(name)
        {
        }

    protected:
        size_t expectedSize() const override { return name.size(); }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                const auto nameLength = static_cast<uint32_t>(name.size() > 511 ? 511 : name.size());
                packet.writeBits(nameLength, 9);
                packet.flushBits();
                packet.append(reinterpret_cast<const uint8_t*>(name.data()), nameLength);
                return true;
            }

            if (m_protocol.expansion >= WoW::Expansion::_Vanilla)
            {
                packet << name;
                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
