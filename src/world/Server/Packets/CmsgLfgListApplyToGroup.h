/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>
#include <string>

namespace AscEmu::Packets
{
    /// A player applies to a listed group: its ticket, the activity, the roles he offers, a comment
    class CmsgLfgListApplyToGroup : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket listingTicket;
        uint32_t activityId = 0;
        std::string comment;
        uint8_t roleMask = 0;

        CmsgLfgListApplyToGroup() : ManagedPacket(CMSG_LFG_LIST_APPLY_TO_GROUP, 14 + 4 + 1 + 1)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 6.x clients have no known layout of this message
            if (!PremadeGroupWire::hasTicket(m_protocol) || m_protocol.isWoD())
                return false;

            PremadeGroupWire::readTicket(packet, m_protocol, listingTicket);
            packet >> activityId >> roleMask;
            packet.resetBitPos();
            const uint32_t commentLength = packet.readBits(8);
            packet.resetBitPos();
            if (packet.hadReadFailure())
                return false;

            comment = packet.readString(commentLength);
            return !packet.hadReadFailure();
        }
    };
}
