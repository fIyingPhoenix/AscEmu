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
    /// 4.x: a pet changed its slot, the pet that was in the new slot (0 for none) took the old one
    class SmsgPetSlotUpdated : public ManagedPacket
    {
    public:
        uint32_t petNumber;
        int32_t newSlot;
        uint32_t swappedPetNumber;
        int32_t oldSlot;

        SmsgPetSlotUpdated() : SmsgPetSlotUpdated(0, 0, 0, 0)
        {
        }

        SmsgPetSlotUpdated(uint32_t petNumber, int32_t newSlot, uint32_t swappedPetNumber, int32_t oldSlot) :
            ManagedPacket(SMSG_PET_SLOT_UPDATED, 4 + 4 + 4 + 4),
            petNumber(petNumber),
            newSlot(newSlot),
            swappedPetNumber(swappedPetNumber),
            oldSlot(oldSlot)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isCata())
                return false;

            packet << newSlot << petNumber << swappedPetNumber << oldSlot;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
