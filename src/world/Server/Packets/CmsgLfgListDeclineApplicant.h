/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// The leader declines an application: the ticket of his group, then the ticket of the application
    class CmsgLfgListDeclineApplicant : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket listingTicket;
        PremadeGroup::Ticket applicationTicket;

        CmsgLfgListDeclineApplicant() : ManagedPacket(CMSG_LFG_LIST_DECLINE_APPLICANT, 14 + 14)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasTicket(m_protocol))
                return false;

            PremadeGroupWire::readTicket(packet, m_protocol, listingTicket);
            PremadeGroupWire::readTicket(packet, m_protocol, applicationTicket);
            return !packet.hadReadFailure();
        }
    };
}
