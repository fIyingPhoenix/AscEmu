/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Utilities/LocationVector.hpp"

#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgTransferPending : public ManagedPacket
    {
    public:
        uint32_t newMapId;
        bool isTransport;
        uint32_t transportId;
        uint32_t oldMapId;

        /// 7.x and later: the place of the player on the map it leaves
        LocationVector oldPosition;

        SmsgTransferPending() : SmsgTransferPending(0, false, 0, 0)
        {
        }

        SmsgTransferPending(uint32_t newMapId, bool isTransport = false, uint32_t transportId = 0, uint32_t oldMapId = 0) :
            ManagedPacket(SMSG_TRANSFER_PENDING, 4),
            newMapId(newMapId),
            isTransport(isTransport),
            transportId(transportId),
            oldMapId(oldMapId)
        {
        }

    protected:
        size_t expectedSize() const override { return 4; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
            {
                // the new map, from 7.x the place on the old map, flags for a ship and a spell (from 11.x one for a taxi path),
                // then the ship and the map it comes from
                packet << int32_t(newMapId);
                if (!m_protocol.isWoD())
                    packet << oldPosition.x << oldPosition.y << oldPosition.z;

                packet.writeBit(isTransport);
                packet.writeBit(false);
                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
                    packet.writeBit(false);
                packet.flushBits();

                if (isTransport)
                    packet << transportId << int32_t(oldMapId);
                return true;
            }

            if (m_protocol.expansion >= WoW::Expansion::_Cata)
            {
                packet.writeBit(0);
                packet.writeBit(0);
            }
            packet << newMapId;

            if (isTransport)
                packet << transportId << oldMapId;

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
