/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "WoWGuid.hpp"
#include <cstdint>

namespace AscEmu::Packets
{
    /// tells the mover the vehicle id it has from now on (0 takes it away), the client answers with
    /// CMSG_SET_VEHICLE_REC_ID_ACK
    class SmsgMoveSetVehicleRecId : public ManagedPacket
    {
    public:
        WoWGuid moverGuid;
        uint32_t vehicleId;
        uint32_t packetCounter;

        SmsgMoveSetVehicleRecId() : SmsgMoveSetVehicleRecId(WoWGuid(), 0, 0)
        {
        }

        SmsgMoveSetVehicleRecId(WoWGuid moverGuid, uint32_t vehicleId, uint32_t packetCounter) :
            ManagedPacket(SMSG_FORCE_SET_VEHICLE_REC_ID, 1 + 8 + 4 + 4),
            moverGuid(moverGuid),
            vehicleId(vehicleId),
            packetCounter(packetCounter)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMop())
            {
                packet.writeBit(moverGuid[0]);
                packet.writeBit(moverGuid[6]);
                packet.writeBit(moverGuid[1]);
                packet.writeBit(moverGuid[3]);
                packet.writeBit(moverGuid[7]);
                packet.writeBit(moverGuid[4]);
                packet.writeBit(moverGuid[5]);
                packet.writeBit(moverGuid[2]);
                packet.flushBits();

                packet.writeByteSeq(moverGuid[6]);
                packet.writeByteSeq(moverGuid[7]);
                packet.writeByteSeq(moverGuid[0]);
                packet.writeByteSeq(moverGuid[3]);
                packet << vehicleId;
                packet << packetCounter;
                packet.writeByteSeq(moverGuid[1]);
                packet.writeByteSeq(moverGuid[5]);
                packet.writeByteSeq(moverGuid[2]);
                packet.writeByteSeq(moverGuid[4]);
                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
