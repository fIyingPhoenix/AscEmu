/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgGuildPartyStateResponse : public ManagedPacket
    {
    public:
        uint32_t neededGuildMembers;
        float xpMultiplier;
        uint32_t currentGuildMembers;
        bool isGuildGroup;

        SmsgGuildPartyStateResponse() : SmsgGuildPartyStateResponse(0, 0.0f, 0, false)
        {
        }

        SmsgGuildPartyStateResponse(uint32_t neededGuildMembers, float xpMultiplier, uint32_t currentGuildMembers, bool isGuildGroup) :
            ManagedPacket(SMSG_GUILD_PARTY_STATE_RESPONSE, 13),
            neededGuildMembers(neededGuildMembers),
            xpMultiplier(xpMultiplier),
            currentGuildMembers(currentGuildMembers),
            isGuildGroup(isGuildGroup)
        {
        }

    protected:
        size_t expectedSize() const override { return 13; }

        bool internalSerialise(WorldPacket& packet) override
        {
            // the layout is known for 5.x only
            if (!m_protocol.isMop())
                return false;

            packet << uint32_t(neededGuildMembers);
            packet << float(xpMultiplier);
            packet << uint32_t(currentGuildMembers);
            packet.writeBit(isGuildGroup);
            packet.flushBits();
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
