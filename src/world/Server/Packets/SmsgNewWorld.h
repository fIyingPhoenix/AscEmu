/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgNewWorld : public ManagedPacket
    {
    public:
        uint32_t mapId;
        LocationVector location;

        /// 11.x and later: the number of this change of map within the session, the first is 1
        uint32_t transferCounter = 0;

        SmsgNewWorld() : SmsgNewWorld(0, {0, 0, 0, 0})
        {
        }

        SmsgNewWorld(uint32_t mapId, LocationVector location) :
            ManagedPacket(SMSG_NEW_WORLD, 20),
            mapId(mapId),
            location(location)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
            {
                // map and place (9.x and later add two floor values), the reason, from 7.x an offset for pending movement,
                // from 11.x the number of the change of map, on 12.x the instance and, except on the 1.60 client, the server
                constexpr uint32_t reasonTeleport = 16;

                packet << int32_t(mapId);
                packet << location.x << location.y << location.z << location.o;
                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
                    packet << int32_t(-1) << int32_t(-1);

                packet << reasonTeleport;
                if (!m_protocol.isWoD())
                    packet << float(0.0f) << float(0.0f) << float(0.0f);
                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
                    packet << transferCounter;
                if (m_protocol.isMidnight())
                    packet << uint64_t(0);
                if (m_protocol.isMidnight() && !m_protocol.isForever())
                    packet << uint32_t(0);
                return true;
            }

            if (m_protocol.expansion < WoW::Expansion::_Cata)
            {
                packet << mapId << location.x << location.y << location.z << location.o;
                return true;
            }
            else if (m_protocol.isMop())
            {
                packet << location.x << mapId << location.y << location.z << location.o;
                return true;
            }
            else if (m_protocol.isCata())
            {
                packet << location.x << location.o << location.z << mapId << location.y;
                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
