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
    /// 6.x and 7.x: the answer to the question whether a player can be challenged to a duel
    class SmsgCanDuelResult : public ManagedPacket
    {
    public:
        uint64_t targetGuid;
        bool isAllowed;

        SmsgCanDuelResult() : SmsgCanDuelResult(0, false)
        {
        }

        SmsgCanDuelResult(uint64_t targetGuid, bool isAllowed) :
            ManagedPacket(SMSG_CAN_DUEL_RESULT, 0),
            targetGuid(targetGuid),
            isAllowed(isAllowed)
        {
        }

    protected:
        size_t expectedSize() const override { return 19; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            packet << WoWGuid(targetGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
            packet.writeBit(isAllowed);
            packet.flushBits();
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
