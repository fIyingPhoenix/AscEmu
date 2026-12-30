/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    // State of the meeting stone queue. The first value is the area of the stone in 1.x and the entry
    // of the dungeon in 2.x, the meaning of the status differs too.
    class SmsgMeetingstoneSetQueue : public ManagedPacket
    {
    public:
        uint32_t dungeonId;
        uint8_t status;

        SmsgMeetingstoneSetQueue() : SmsgMeetingstoneSetQueue(0, 0)
        {
        }

        SmsgMeetingstoneSetQueue(uint32_t dungeonId, uint8_t status) :
            ManagedPacket(SMSG_MEETINGSTONE_SETQUEUE, 0),
            dungeonId(dungeonId),
            status(status)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return 4 + 1;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isTbc() && !m_protocol.isClassic())
                return false;

            packet << dungeonId << status;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
