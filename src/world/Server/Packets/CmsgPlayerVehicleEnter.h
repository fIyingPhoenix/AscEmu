/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgPlayerVehicleEnter : public ManagedPacket
    {
    public:
        uint64_t guid;

        CmsgPlayerVehicleEnter() : CmsgPlayerVehicleEnter(0)
        {
        }

        CmsgPlayerVehicleEnter(uint64_t guid) :
            ManagedPacket(CMSG_PLAYER_VEHICLE_ENTER, 0),
            guid(guid)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                WoWGuid128 vehicleGuid;
                packet >> vehicleGuid;
                guid = WoWGuid::fromGuid128(vehicleGuid).getRawGuid();
                return !packet.hadReadFailure();
            }

            if (m_protocol.isMop())
            {
                // one byte holding the guid bits
                if (packet.remaining() < 1)
                    return false;

                WoWGuid vehicleGuid;
                vehicleGuid[5] = packet.readBit();
                vehicleGuid[7] = packet.readBit();
                vehicleGuid[3] = packet.readBit();
                vehicleGuid[0] = packet.readBit();
                vehicleGuid[2] = packet.readBit();
                vehicleGuid[4] = packet.readBit();
                vehicleGuid[6] = packet.readBit();
                vehicleGuid[1] = packet.readBit();

                packet.readByteSeq(vehicleGuid[5]);
                packet.readByteSeq(vehicleGuid[3]);
                packet.readByteSeq(vehicleGuid[1]);
                packet.readByteSeq(vehicleGuid[2]);
                packet.readByteSeq(vehicleGuid[7]);
                packet.readByteSeq(vehicleGuid[0]);
                packet.readByteSeq(vehicleGuid[6]);
                packet.readByteSeq(vehicleGuid[4]);

                guid = vehicleGuid.getRawGuid();
                return !packet.hadReadFailure();
            }

            packet >> guid;
            return true;
        }
    };
}
