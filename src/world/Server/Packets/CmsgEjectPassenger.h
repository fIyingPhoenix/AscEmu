/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgEjectPassenger : public ManagedPacket
    {
    public:
        uint64_t guid;

        CmsgEjectPassenger() : CmsgEjectPassenger(0)
        {
        }

        CmsgEjectPassenger(uint64_t guid) :
            ManagedPacket(CMSG_EJECT_PASSENGER, 0),
            guid(guid)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                WoWGuid128 passengerGuid;
                packet >> passengerGuid;
                guid = WoWGuid::fromGuid128(passengerGuid).getRawGuid();
                return !packet.hadReadFailure();
            }

            if (m_protocol.isMop())
            {
                // one byte holding the guid bits
                if (packet.remaining() < 1)
                    return false;

                WoWGuid passengerGuid;
                passengerGuid[4] = packet.readBit();
                passengerGuid[2] = packet.readBit();
                passengerGuid[1] = packet.readBit();
                passengerGuid[6] = packet.readBit();
                passengerGuid[5] = packet.readBit();
                passengerGuid[0] = packet.readBit();
                passengerGuid[7] = packet.readBit();
                passengerGuid[3] = packet.readBit();

                packet.readByteSeq(passengerGuid[2]);
                packet.readByteSeq(passengerGuid[7]);
                packet.readByteSeq(passengerGuid[0]);
                packet.readByteSeq(passengerGuid[6]);
                packet.readByteSeq(passengerGuid[4]);
                packet.readByteSeq(passengerGuid[3]);
                packet.readByteSeq(passengerGuid[5]);
                packet.readByteSeq(passengerGuid[1]);

                guid = passengerGuid.getRawGuid();
                return !packet.hadReadFailure();
            }

            if (m_protocol.expansion >= WoW::Expansion::_WotLK)
            {
                packet >> guid;
                return true;
            }
            else
            {
                return false;
            }
        }
    };
}
