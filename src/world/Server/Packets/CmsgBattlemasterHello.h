/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgBattlemasterHello : public ManagedPacket
    {
    public:
        WoWGuid guid;

        CmsgBattlemasterHello() : CmsgBattlemasterHello(0)
        {
        }

        CmsgBattlemasterHello(uint64_t guid) :
            ManagedPacket(CMSG_BATTLEMASTER_HELLO, 8),
            guid(guid)
        {
        }

        bool deserialise(WorldPacket& packet) override
        {
            // 6.x and 7.x pack the guid, the message is shorter than the one of older versions
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return internalDeserialise(packet);

            return ManagedPacket::deserialise(packet);
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                WoWGuid128 battlemasterGuid;
                packet >> battlemasterGuid;
                guid = WoWGuid::fromGuid128(battlemasterGuid);
                return !packet.hadReadFailure();
            }

            uint64_t unpacked_guid;
            packet >> unpacked_guid;
            guid.init(unpacked_guid);
            return true;
        }
    };
}
