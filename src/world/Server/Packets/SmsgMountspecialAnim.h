/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgMountspecialAnim : public ManagedPacket
    {
    public:
        uint64_t playerGuid;

        SmsgMountspecialAnim() : SmsgMountspecialAnim(0)
        {
        }

        SmsgMountspecialAnim(uint64_t playerGuid) :
            ManagedPacket(SMSG_MOUNTSPECIAL_ANIM, 0),
            playerGuid(playerGuid)
        {
        }

    protected:

        size_t expectedSize() const override { return 8; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
                packet << WoWGuid(playerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
            else
                packet << playerGuid;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
