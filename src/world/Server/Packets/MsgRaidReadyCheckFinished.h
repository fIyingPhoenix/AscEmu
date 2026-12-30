/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    class MsgRaidReadyCheckFinished : public ManagedPacket
    {
    public:
        MsgRaidReadyCheckFinished() :
            ManagedPacket(MSG_RAID_READY_CHECK_FINISHED, 0)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& /*packet*/) override
        {
            // 2.x and 3.x: the message has no content
            return m_protocol.isTbc() || m_protocol.isWotlk();
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override
        {
            return m_protocol.isTbc() || m_protocol.isWotlk();
        }
    };
}
