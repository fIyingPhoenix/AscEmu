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
    /// The leader takes his group off the list
    class CmsgLfgListLeave : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket ticket;

        CmsgLfgListLeave() : ManagedPacket(CMSG_LFG_LIST_LEAVE, 14)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasTicket(m_protocol))
                return false;

            PremadeGroupWire::readTicket(packet, m_protocol, ticket);
            return !packet.hadReadFailure();
        }
    };
}
