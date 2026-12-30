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
    /// the client confirms a movement state the server forced on a unit it controls.
    /// The movement block behind the counter is not read here.
    class CmsgMoveStateAck : public ManagedPacket
    {
    public:
        WoWGuid guid;
        uint32_t counter;

        CmsgMoveStateAck(uint16_t opcode) :
            ManagedPacket(opcode, 1 + 4),
            counter(0)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 3.x: the mover as a packed guid and the counter of the forced change
            if (!m_protocol.isWotlk())
                return false;

            packet >> guid >> counter;
            return true;
        }
    };
}
