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
    /// State of a running search: its ticket, a status byte and one bit
    class SmsgLfgListSearchStatus : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket ticket;
        uint8_t status = 0;
        bool flag = false;

        SmsgLfgListSearchStatus() : SmsgLfgListSearchStatus(PremadeGroup::Ticket{}, 0, false)
        {
        }

        SmsgLfgListSearchStatus(PremadeGroup::Ticket ticket, uint8_t status, bool flag) :
            ManagedPacket(SMSG_LFG_LIST_SEARCH_STATUS, 18 + 4 + 4 + 8 + 1 + 1 + 1),
            ticket(ticket),
            status(status),
            flag(flag)
        {
        }

    protected:
        size_t expectedSize() const override { return 18 + 4 + 4 + 8 + 1 + 1 + 1; }

        bool internalSerialise(WorldPacket& packet) override
        {
            // 6.x clients have no known layout of this message; the Forever client has the layout of 9.x
            if (!PremadeGroupWire::hasTicket(m_protocol) || m_protocol.isWoD())
                return false;

            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, ticket);
            packet << uint8_t(status);
            packet.writeBit(flag ? 1 : 0);
            packet.flushBits();
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
