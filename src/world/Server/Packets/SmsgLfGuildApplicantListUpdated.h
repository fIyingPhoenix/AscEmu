/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    class SmsgLfGuildApplicantListUpdated : public ManagedPacket
    {
    public:
        SmsgLfGuildApplicantListUpdated() : ManagedPacket(SMSG_LF_GUILD_APPLICANT_LIST_UPDATED, 0)
        {
        }

    protected:
        size_t expectedSize() const override { return 0; }

        bool internalSerialise(WorldPacket& packet) override
        {
            // 6.x and 7.x know the empty notice under an own name
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                packet.setOpcode(SMSG_LF_GUILD_APPLICANT_LIST_CHANGED);

            return m_protocol.expansion >= WoW::Expansion::_Cata;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
