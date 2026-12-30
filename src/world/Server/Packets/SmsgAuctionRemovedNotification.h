/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "ItemInstanceHelpers.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgAuctionRemovedNotification : public ManagedPacket
    {
    public:
        uint32_t auctionId;
        uint32_t itemEntry;
        uint32_t itemRandomPropertyId;
        uint32_t itemPropertySeed = 0;

        SmsgAuctionRemovedNotification(uint32_t auctionId, uint32_t itemEntry, uint32_t itemRandomPropertyId) :
            ManagedPacket(SMSG_AUCTION_REMOVED_NOTIFICATION, 0),
            auctionId(auctionId),
            itemEntry(itemEntry),
            itemRandomPropertyId(itemRandomPropertyId)
        {
        }

    protected:
        size_t expectedSize() const override { return 4 + 4 + 4; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // an auction closed without a sale: no bid, no money to wait for
                packet.setOpcode(SMSG_AUCTION_CLOSED_NOTIFICATION);

                packet << auctionId << uint64_t(0);
                writeItemInstance(packet, m_protocol, itemEntry, static_cast<int32_t>(itemRandomPropertyId),
                    static_cast<int32_t>(itemPropertySeed));
                packet << float(0.0f);
                packet.writeBit(false);
                packet.flushBits();
                return true;
            }

            packet << auctionId;
            packet << itemEntry;
            packet << itemRandomPropertyId;

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
