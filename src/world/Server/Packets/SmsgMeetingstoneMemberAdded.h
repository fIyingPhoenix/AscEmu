/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    // Tells a group that the queue has added a member. The guid is not packed.
    class SmsgMeetingstoneMemberAdded : public ManagedPacket
    {
    public:
        uint64_t guid = 0;

        SmsgMeetingstoneMemberAdded() : SmsgMeetingstoneMemberAdded(0)
        {
        }

        explicit SmsgMeetingstoneMemberAdded(uint64_t guid) :
            ManagedPacket(SMSG_MEETINGSTONE_MEMBER_ADDED, 8),
            guid(guid)
        {
        }

    protected:
        size_t expectedSize() const override { return 8; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isTbc() && !m_protocol.isClassic())
                return false;

            packet << guid;
            return true;
        }
    };
}
