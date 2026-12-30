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
    /// Tells an applicant what became of his application: both tickets, the time the invitation ends, the
    /// result, the role and the new state
    class SmsgLfgListApplicationStatusUpdate : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket applicationTicket;
        PremadeGroup::Ticket listingTicket;
        uint32_t inviteExpireSeconds = 0;
        uint8_t result = 0;
        uint8_t role = 0;
        uint8_t applicationStatus = 0;

        SmsgLfgListApplicationStatusUpdate() : SmsgLfgListApplicationStatusUpdate(PremadeGroup::Ticket{}, PremadeGroup::Ticket{}, 0, 0, 0, 0)
        {
        }

        SmsgLfgListApplicationStatusUpdate(PremadeGroup::Ticket applicationTicket, PremadeGroup::Ticket listingTicket, uint32_t inviteExpireSeconds, uint8_t result, uint8_t role,
            uint8_t applicationStatus) :
            ManagedPacket(SMSG_LFG_LIST_INVITE_RESPONCE, 18 + 12 + 18 + 12 + 4 + 1 + 1 + 1),
            applicationTicket(applicationTicket),
            listingTicket(listingTicket),
            inviteExpireSeconds(inviteExpireSeconds),
            result(result),
            role(role),
            applicationStatus(applicationStatus)
        {
        }

    protected:
        size_t expectedSize() const override { return 18 + 12 + 18 + 12 + 4 + 1 + 1 + 1; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasApplications(m_protocol))
                return false;

            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, applicationTicket);
            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, listingTicket);
            packet << uint32_t(PremadeGroupWire::secondsFromNow(inviteExpireSeconds));
            packet << uint8_t(result);
            packet << uint8_t(role);
            packet.writeBits(static_cast<uint32_t>(applicationStatus), 4);
            packet.flushBits();
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
