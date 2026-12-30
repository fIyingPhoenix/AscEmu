/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>
#include <vector>

namespace AscEmu::Packets
{
    /// The leader invites an application: the ticket of his group, the ticket of the application, the role of
    /// every member of the application
    class CmsgLfgListInviteApplicant : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket listingTicket;
        PremadeGroup::Ticket applicationTicket;
        std::vector<PremadeGroup::InvitedRole> roles;

        CmsgLfgListInviteApplicant() : ManagedPacket(CMSG_LFG_LIST_INVITE_APPLICANT, 14 + 14 + 4)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasApplications(m_protocol))
                return false;

            uint32_t roleCount = 0;
            PremadeGroupWire::readTicket(packet, m_protocol, listingTicket);
            PremadeGroupWire::readTicket(packet, m_protocol, applicationTicket);
            packet >> roleCount;

            // a member takes at least the two mask bytes of his guid and his role
            if (packet.hadReadFailure() || roleCount > packet.remaining() / 3)
                return false;

            roles.clear();
            roles.reserve(roleCount);
            for (uint32_t i = 0; i < roleCount; ++i)
            {
                WoWGuid128 player;
                PremadeGroup::InvitedRole invited;
                packet >> player >> invited.role;
                invited.playerGuid = WoWGuid::fromGuid128(player).getRawGuid();
                roles.push_back(invited);
            }

            return !packet.hadReadFailure();
        }
    };
}
