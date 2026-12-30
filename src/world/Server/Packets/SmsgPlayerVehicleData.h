/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgPlayerVehicleData : public ManagedPacket
    {
    public:
        WoWGuid targetGuid;
        uint32_t vehicleId;

        SmsgPlayerVehicleData() : SmsgPlayerVehicleData(WoWGuid(), 0)
        {
        }

        SmsgPlayerVehicleData(WoWGuid targetGuid, uint32_t vehicleId) :
            ManagedPacket(SMSG_PLAYER_VEHICLE_DATA, 8 + 4),
            targetGuid(targetGuid),
            vehicleId(vehicleId)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
            {
                // the unit and the record of its vehicle
                packet << targetGuid.toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << int32_t(vehicleId);
                return true;
            }

            if (m_protocol.isMop())
            {
                packet.writeBit(targetGuid[5]);
                packet.writeBit(targetGuid[7]);
                packet.writeBit(targetGuid[2]);
                packet.writeBit(targetGuid[1]);
                packet.writeBit(targetGuid[4]);
                packet.writeBit(targetGuid[0]);
                packet.writeBit(targetGuid[3]);
                packet.writeBit(targetGuid[6]);
                packet.flushBits();

                packet.writeByteSeq(targetGuid[5]);
                packet.writeByteSeq(targetGuid[7]);
                packet.writeByteSeq(targetGuid[4]);
                packet.writeByteSeq(targetGuid[6]);
                packet.writeByteSeq(targetGuid[2]);
                packet.writeByteSeq(targetGuid[1]);
                packet.writeByteSeq(targetGuid[3]);
                packet.writeByteSeq(targetGuid[0]);

                packet << vehicleId;
                return true;
            }

            if (m_protocol.expansion > WoW::Expansion::_TBC)
            {
                packet << targetGuid << vehicleId;
                return true;
            }
            else
            {
                return false;
            }
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
