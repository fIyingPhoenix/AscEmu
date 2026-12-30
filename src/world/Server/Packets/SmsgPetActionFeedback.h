/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgPetActionFeedback : public ManagedPacket
    {
    public:
        uint8_t message;

        SmsgPetActionFeedback() : SmsgPetActionFeedback(0)
        {
        }

        SmsgPetActionFeedback(uint8_t message) :
            ManagedPacket(SMSG_PET_ACTION_FEEDBACK, 1),
            message(message)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            // 11.x and later: the feedback in four bytes, then the spell it is about
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
            {
                packet << int32_t(message) << int32_t(0);
                return true;
            }

            // 6.x to 10.x: the spell the feedback is about stands before it
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Dragonflight)))
                packet << int32_t(0);

            packet << message;

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
