/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    // The queue is still looking for members, no content.
    class SmsgMeetingstoneInProgress : public ManagedPacket
    {
    public:
        SmsgMeetingstoneInProgress() : ManagedPacket(SMSG_MEETINGSTONE_IN_PROGRESS, 0)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& /*packet*/) override
        {
            return m_protocol.isTbc() || m_protocol.isClassic();
        }
    };
}
