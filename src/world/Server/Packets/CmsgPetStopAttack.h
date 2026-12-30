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
    class CmsgPetStopAttack : public ManagedPacket
    {
    public:
        WoWGuid guid;

        CmsgPetStopAttack() : CmsgPetStopAttack(0)
        {
        }

        CmsgPetStopAttack(uint64_t guid) :
            ManagedPacket(CMSG_PET_STOP_ATTACK, 1),
            guid(guid)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                WoWGuid128 petGuid;
                packet >> petGuid;
                guid = WoWGuid::fromGuid128(petGuid);
                return !packet.hadReadFailure();
            }

            if (m_protocol.isMop())
            {
                guid[7] = packet.readBit();
                guid[5] = packet.readBit();
                guid[1] = packet.readBit();
                guid[6] = packet.readBit();
                guid[0] = packet.readBit();
                guid[2] = packet.readBit();
                guid[4] = packet.readBit();
                guid[3] = packet.readBit();

                packet.readByteSeq(guid[2]);
                packet.readByteSeq(guid[5]);
                packet.readByteSeq(guid[0]);
                packet.readByteSeq(guid[4]);
                packet.readByteSeq(guid[1]);
                packet.readByteSeq(guid[7]);
                packet.readByteSeq(guid[6]);
                packet.readByteSeq(guid[3]);
                return true;
            }

            // 1.x to 4.x: the pet as a full guid
            if (m_protocol.expansion > WoW::Expansion::_Cata || packet.remaining() < 8)
                return false;

            uint64_t unpackedGuid;
            packet >> unpackedGuid;
            guid.init(unpackedGuid);
            return true;
        }
    };
}
