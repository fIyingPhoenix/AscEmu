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
    /// State of the own listed group: ticket, request, the time it stays listed, the reason of the message and
    /// whether the group is listed
    class SmsgLfgListUpdateStatus : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket listingTicket;
        PremadeGroup::ListingRequest request;
        uint32_t remainingSeconds = 0;
        uint8_t reason = 0;
        bool listed = false;
        uint32_t categoryId = 0;        // category of the listed activity, the Forever client is sent it

        SmsgLfgListUpdateStatus() : SmsgLfgListUpdateStatus(PremadeGroup::Ticket{}, PremadeGroup::ListingRequest{}, 0, 0, false)
        {
        }

        SmsgLfgListUpdateStatus(PremadeGroup::Ticket listingTicket, PremadeGroup::ListingRequest request, uint32_t remainingSeconds, uint8_t reason, bool listed) :
            ManagedPacket(SMSG_LFG_LIST_UPDATE_STATUS, 64),
            listingTicket(listingTicket),
            request(std::move(request)),
            remainingSeconds(remainingSeconds),
            reason(reason),
            listed(listed)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return 96 + request.name.size() + request.comment.size() + request.voiceChat.size();
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isForever())
                return writeForever(packet);

            if (!PremadeGroupWire::hasListingRequest(m_protocol))
                return false;

            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, listingTicket);
            if (m_protocol.isWoD())
            {
                // 6.x: the request, then the seconds the group stays listed and the reason
                PremadeGroupWire::writeListingRequest(packet, m_protocol, request);
                packet << uint32_t(remainingSeconds);
                packet << uint8_t(reason);
            }
            else
            {
                // 7.x and 8.x: the time the listing ends and the reason, then the request
                packet << uint32_t(PremadeGroupWire::secondsFromNow(remainingSeconds));
                packet << uint8_t(reason);
                PremadeGroupWire::writeListingRequest(packet, m_protocol, request);
            }
            packet.writeBit(listed ? 1 : 0);
            packet.flushBits();
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }

    private:
        /// The Forever client: ticket, the request, the time the listing ends, one byte, three bits with the
        /// listed state first, the leader and one byte. A group that is not listed is sent without activity,
        /// category and end time. The requester of the ticket is taken as the leader.
        bool writeForever(WorldPacket& packet)
        {
            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, listingTicket);
            PremadeGroupWire::writeForeverListingRequest(packet, listed ? request : PremadeGroup::ListingRequest{}, listed ? categoryId : 0);
            packet << int64_t(listed ? PremadeGroupWire::secondsFromNow(remainingSeconds) : uint32_t(0));
            packet << uint8_t(0);                                       // meaning unknown
            packet.writeBit(listed ? 1 : 0);
            packet.writeBit(1);                                         // set in every state, meaning unknown
            packet.writeBit(1);                                         // set in every state, meaning unknown
            packet.flushBits();
            packet << WoWGuid(listingTicket.requesterGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
            packet << uint8_t(0);                                       // meaning unknown
            return true;
        }
    };
}
