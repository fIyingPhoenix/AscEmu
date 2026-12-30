/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    class CmsgGroupInviteResponse : public ManagedPacket
    {
    public:
        bool isAccepted;

        CmsgGroupInviteResponse() : CmsgGroupInviteResponse(false)
        {
        }

        CmsgGroupInviteResponse(bool isAccepted) :
            ManagedPacket(CMSG_GROUP_INVITE_RESPONSE, 1),
            isAccepted(isAccepted)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
            {
                // flags for the party index, the answer and the roles; then the index and the roles when flagged
                const bool hasPartyIndex = packet.readBit();
                isAccepted = packet.readBit();
                const bool hasRoles = packet.readBit();
                if (hasPartyIndex)
                    packet.readSkip<uint8_t>();
                if (hasRoles)
                    packet.readSkip<uint8_t>();
                return !packet.hadReadFailure();
            }

            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Shadowlands)))
            {
                // party index, answer, and the roles when the flag is set
                packet.readSkip<uint8_t>();
                isAccepted = packet.readBit();
                if (packet.readBit())
                    packet.readSkip<int32_t>();
                return !packet.hadReadFailure();
            }

            if (m_protocol.isCata())
            {
                packet.readBit();   // unk
                isAccepted = packet.readBit();

                return true;
            }
            else if (m_protocol.isMop())
            {
                packet.readSkip<uint8_t>();
                packet.readBit();   // unk
                isAccepted = packet.readBit();

                return true;
            }

            return false;
        }
    };
}
