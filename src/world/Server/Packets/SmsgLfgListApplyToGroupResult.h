/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>
#include <utility>

namespace AscEmu::Packets
{
    /// Answer to an application: both tickets, the time the application or the invitation ends, the result,
    /// the role, the group as the search shows it and the state of the application
    class SmsgLfgListApplyToGroupResult : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket applicationTicket;
        PremadeGroup::Ticket listingTicket;
        uint32_t inviteExpireSeconds = 0;
        uint8_t result = 0;
        uint8_t role = 0;
        uint8_t applicationStatus = 0;
        PremadeGroup::SearchResult group;

        SmsgLfgListApplyToGroupResult() : SmsgLfgListApplyToGroupResult(PremadeGroup::Ticket{}, PremadeGroup::Ticket{}, 0, 0, 0, 0, PremadeGroup::SearchResult{})
        {
        }

        SmsgLfgListApplyToGroupResult(PremadeGroup::Ticket applicationTicket, PremadeGroup::Ticket listingTicket, uint32_t inviteExpireSeconds, uint8_t result, uint8_t role,
            uint8_t applicationStatus, PremadeGroup::SearchResult group) :
            ManagedPacket(SMSG_LFG_LIST_APPLY_TO_GROUP_RESPONCE, 64),
            applicationTicket(applicationTicket),
            listingTicket(listingTicket),
            inviteExpireSeconds(inviteExpireSeconds),
            result(result),
            role(role),
            applicationStatus(applicationStatus),
            group(std::move(group))
        {
        }

    protected:
        size_t expectedSize() const override { return 64 + PremadeGroupWire::searchResultSize(group); }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasApplications(m_protocol))
                return false;

            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, applicationTicket);
            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, listingTicket);
            packet << uint32_t(PremadeGroupWire::secondsFromNow(inviteExpireSeconds));
            packet << uint8_t(result);
            packet << uint8_t(role);
            PremadeGroupWire::writeSearchResult(packet, m_protocol, m_receiverMapId, group);
            packet.writeBits(static_cast<uint32_t>(applicationStatus), 4);
            packet.flushBits();
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
