/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// The mails with auction money a player still waits for. The server mails the money of a sale at
    /// once, so the list is always empty.
    class SmsgAuctionListPendingSales : public ManagedPacket
    {
    public:
        SmsgAuctionListPendingSales() :
            ManagedPacket(SMSG_AUCTION_LIST_PENDING_SALES, 8)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isWoD() && !m_protocol.isLegion())
                return false;

            // listed mails, mails in all
            packet << uint32_t(0) << int32_t(0);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
