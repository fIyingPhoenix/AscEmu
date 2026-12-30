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
    /// The leader changes his listed group
    class CmsgLfgListUpdateRequest : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket ticket;
        PremadeGroup::ListingRequest request;

        CmsgLfgListUpdateRequest() : ManagedPacket(CMSG_LFG_LIST_UPDATE_REQUEST, 14 + 4 + 4 + 4)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasListingRequest(m_protocol))
                return false;

            PremadeGroupWire::readTicket(packet, m_protocol, ticket);
            if (packet.hadReadFailure())
                return false;

            return PremadeGroupWire::readListingRequest(packet, m_protocol, request);
        }
    };
}
