/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ItemInstanceHelpers.h"
#include "Management/AuctionHouse.h"
#include "Network/WorldPacket.hpp"
#include "Server/ClientProtocol.hpp"
#include "WoWGuid.hpp"

#include <cstdint>

namespace AscEmu::Packets
{
    // one auction of a list for 6.x and 7.x clients. The item guid, the account of the owner and the end time are
    // held back, the bidder and the bid are sent.
    inline void writeAuctionItem(WorldPacket& packet, WoW::ClientProtocol const& protocol, uint32_t mapId, AuctionPacketList const& auction)
    {
        uint32_t enchantmentCount = 0;
        for (const auto& enchantment : auction.itemEnchantment)
        {
            if (enchantment.Id != 0)
                ++enchantmentCount;
        }

        writeItemInstance(packet, protocol, auction.itemEntry, static_cast<int32_t>(auction.propertiesId), static_cast<int32_t>(auction.propertySeed));
        packet << int32_t(auction.stackCount);
        packet << int32_t(auction.chargesLeft);
        if (protocol.isWoD())
            packet << enchantmentCount;
        packet << int32_t(auction.unknown);                             // flags
        packet << int32_t(auction.Id);
        packet << WoWGuid(auction.ownerGuid).toGuid128(protocol.realmId, mapId);
        packet << auction.startPrice;
        packet << auction.outBid;
        packet << auction.buyoutPrice;
        packet << int32_t(auction.expireTime);
        packet << uint8_t(0);                                           // reason of removal

        const auto writeEnchantments = [&]()
        {
            uint8_t slot = 0;
            for (const auto& enchantment : auction.itemEnchantment)
            {
                if (enchantment.Id != 0)
                {
                    packet << int32_t(enchantment.Id);
                    packet << enchantment.duration;
                    packet << int32_t(enchantment.charges);
                    packet << slot;
                }
                ++slot;
            }
        };

        if (protocol.isWoD())
        {
            writeEnchantments();
        }
        else
        {
            packet.writeBits(enchantmentCount, 4);
            packet.writeBits(0, 2);                                     // gems
        }

        packet.writeBit(true);                                          // server side details are held back
        packet.writeBit(false);                                         // the bid is shown
        packet.flushBits();

        if (!protocol.isWoD())
            writeEnchantments();

        packet << (auction.highestBidderGuid != 0 ? WoWGuid(auction.highestBidderGuid).toGuid128(protocol.realmId, mapId) : WoWGuid128());
        packet << auction.highestBid;
    }
}
