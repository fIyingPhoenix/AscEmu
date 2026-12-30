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
    /// Answer to the listing of a group: the ticket of the listing and two result bytes
    class SmsgLfgListJoinResult : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket listingTicket;
        uint8_t result = 0;
        uint8_t resultDetail = 0;

        SmsgLfgListJoinResult() : SmsgLfgListJoinResult(PremadeGroup::Ticket{}, 0, 0)
        {
        }

        SmsgLfgListJoinResult(PremadeGroup::Ticket listingTicket, uint8_t result, uint8_t resultDetail) :
            ManagedPacket(SMSG_LFG_LIST_JOIN_RESULT, 18 + 4 + 4 + 4 + 1 + 1),
            listingTicket(listingTicket),
            result(result),
            resultDetail(resultDetail)
        {
        }

    protected:
        size_t expectedSize() const override { return 18 + 4 + 4 + 4 + 1 + 1; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasListingRequest(m_protocol))
                return false;

            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, listingTicket);
            if (m_protocol.isBfA())
            {
                // 8.x: the detail first
                packet << uint8_t(resultDetail);
                packet << uint8_t(result);
            }
            else
            {
                packet << uint8_t(result);
                packet << uint8_t(resultDetail);
            }
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
