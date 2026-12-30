/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "AuctionItemHelpers.h"
#include "ManagedPacket.h"
#include "Management/AuctionHouse.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace AscEmu::Packets
{
    class SmsgAuctionListResult : public ManagedPacket
    {
    public:
        uint32_t listItemCount;
        std::vector<AuctionPacketList> auctionPacketList;
        uint32_t totalCount;
        uint32_t unknown;

        SmsgAuctionListResult() : SmsgAuctionListResult(0, {}, 0, 0)
        {
        }

        SmsgAuctionListResult(uint32_t listItemCount, std::vector<AuctionPacketList> auctionPacketList, uint32_t totalCount, uint32_t unknown = 0) :
            ManagedPacket(SMSG_AUCTION_LIST_RESULT, 24),
            listItemCount(listItemCount),
            auctionPacketList(std::move(auctionPacketList)),
            totalCount(totalCount),
            unknown(unknown)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // count, total, delay until the next query; the flag for usable items stands after the items in 6.x
                // and before them in 7.x
                packet << listItemCount << totalCount << unknown;
                if (m_protocol.isLegion())
                {
                    packet.writeBit(false);
                    packet.flushBits();
                }

                for (const auto& itemList : auctionPacketList)
                    writeAuctionItem(packet, m_protocol, m_receiverMapId, itemList);

                if (m_protocol.isWoD())
                {
                    packet.writeBit(false);
                    packet.flushBits();
                }
                return true;
            }

            packet << listItemCount;

            for (const auto& itemList : auctionPacketList)
                itemList.serialise(packet, m_protocol);

            packet << totalCount;
            packet << unknown;

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
