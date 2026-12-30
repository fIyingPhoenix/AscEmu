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
    /// An applicant answers the invitation of a listed group: the ticket of his application and one bit
    class CmsgLfgListInviteResponse : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket applicationTicket;
        bool accept = false;

        CmsgLfgListInviteResponse() : ManagedPacket(CMSG_LFG_LIST_INVITE_RESPONSE, 14 + 1)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasTicket(m_protocol))
                return false;

            PremadeGroupWire::readTicket(packet, m_protocol, applicationTicket);
            packet.resetBitPos();
            accept = packet.readBit();
            packet.resetBitPos();
            return !packet.hadReadFailure();
        }
    };
}
