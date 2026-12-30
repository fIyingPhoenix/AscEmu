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
    class SmsgAuctionBidderNotification : public ManagedPacket
    {
    public:
        uint32_t houseId;
        uint32_t auctionId;
        uint64_t newBidderGuid;
        uint64_t newHighestBid;
        uint64_t outBid;
        uint32_t itemEntry;
        uint32_t unknown = 0;
        uint32_t itemRandomPropertyId = 0;
        uint32_t itemPropertySeed = 0;

        SmsgAuctionBidderNotification() : SmsgAuctionBidderNotification(0, 0, 0, 0, 0, 0)
        {
        }

        SmsgAuctionBidderNotification(uint32_t houseId, uint32_t auctionId, uint64_t newBidderGuid,
            uint64_t newHighestBid, uint64_t outBid, uint32_t itemEntry) :
            ManagedPacket(SMSG_AUCTION_BIDDER_NOTIFICATION, 0),
            houseId(houseId),
            auctionId(auctionId),
            newBidderGuid(newBidderGuid),
            newHighestBid(newHighestBid),
            outBid(outBid),
            itemEntry(itemEntry)
        {
        }

    protected:
        bool uses64BitGold() const noexcept
        {
            return m_protocol.isContentAtLeast(WoW::Expansion::_Cata);
        }

        size_t expectedSize() const override
        {
            return uses64BitGold() ? 32 : 40;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // without a new bid the bidder won the auction, with one he was outbid
                const bool won = newHighestBid == 0;
                packet.setOpcode(won ? SMSG_AUCTION_WON_NOTIFICATION : SMSG_AUCTION_OUTBID_NOTIFICATION);

                packet << auctionId;
                packet << WoWGuid(newBidderGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                writeItemInstance(packet, m_protocol, itemEntry, static_cast<int32_t>(itemRandomPropertyId),
                    static_cast<int32_t>(itemPropertySeed));

                if (!won)
                    packet << newHighestBid << outBid;
                return true;
            }

            packet << houseId << auctionId << newBidderGuid;

            if (uses64BitGold())
            {
                packet << static_cast<uint32_t>(newHighestBid);
                packet << static_cast<uint32_t>(outBid);
            }
            else
            {
                packet << newHighestBid << outBid;
            }

            packet << itemEntry << unknown;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
