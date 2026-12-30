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
    class CmsgSetPetSlot : public ManagedPacket
    {
    public:
        uint32_t petNumber = 0;
        uint8_t slot = 0;
        WoWGuid stableMasterGuid;

        CmsgSetPetSlot() : ManagedPacket(CMSG_SET_PET_SLOT, 4 + 1 + 1)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!m_protocol.isCata())
                return false;

            packet >> petNumber >> slot;

            stableMasterGuid[3] = packet.readBit();
            stableMasterGuid[2] = packet.readBit();
            stableMasterGuid[0] = packet.readBit();
            stableMasterGuid[7] = packet.readBit();
            stableMasterGuid[5] = packet.readBit();
            stableMasterGuid[6] = packet.readBit();
            stableMasterGuid[1] = packet.readBit();
            stableMasterGuid[4] = packet.readBit();

            packet.readByteSeq(stableMasterGuid[5]);
            packet.readByteSeq(stableMasterGuid[3]);
            packet.readByteSeq(stableMasterGuid[1]);
            packet.readByteSeq(stableMasterGuid[7]);
            packet.readByteSeq(stableMasterGuid[4]);
            packet.readByteSeq(stableMasterGuid[0]);
            packet.readByteSeq(stableMasterGuid[6]);
            packet.readByteSeq(stableMasterGuid[2]);
            return true;
        }
    };
}
