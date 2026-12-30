/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace AscEmu::Packets
{
    /// Changes of groups a search has shown. Every group is sent whole, a group that left the list only with
    /// its ticket and the delisted bit.
    class SmsgLfgListSearchResultUpdate : public ManagedPacket
    {
    public:
        std::vector<PremadeGroup::SearchResult> updates;

        SmsgLfgListSearchResultUpdate() : SmsgLfgListSearchResultUpdate(std::vector<PremadeGroup::SearchResult>{})
        {
        }

        SmsgLfgListSearchResultUpdate(std::vector<PremadeGroup::SearchResult> updates) :
            ManagedPacket(SMSG_LFG_LIST_SEARCH_RESULT_UPDATE, 4),
            updates(std::move(updates))
        {
        }

    protected:
        size_t expectedSize() const override
        {
            size_t size = 4;
            for (const auto& update : updates)
                size += m_protocol.isForever() ? PremadeGroupWire::foreverSearchResultSize(update) : PremadeGroupWire::searchResultSize(update);
            return size;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isForever())
                return writeForever(packet);

            // of the other clients only the 7.3 layout is known
            if (!m_protocol.isLegion())
                return false;

            packet << static_cast<uint32_t>(updates.size());
            for (const auto& update : updates)
            {
                const bool present = !update.isDelisted;
                const uint64_t lastTouched = update.lastTouchedAnyGuid != 0 ? update.lastTouchedAnyGuid : update.leaderGuid;

                PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, update.listingTicket);
                packet << uint32_t(update.resultId);
                packet << static_cast<uint32_t>(present ? update.members.size() : 0);
                if (present)
                {
                    for (const auto& member : update.members)
                        packet << uint8_t(member.classId) << uint8_t(member.role);
                }

                // which parts follow or have changed: leader, realm, encounters, delisted, title, who touched
                // the listing, its name, its comment and its voice chat last, item level, auto accept, honor
                // level, private
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(update.isDelisted ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.writeBit(present ? 1 : 0);
                packet.flushBits();

                PremadeGroupWire::writeListingRequest(packet, m_protocol, present ? update.request : PremadeGroup::ListingRequest{});

                if (!present)
                    continue;

                packet << WoWGuid(update.leaderGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << uint32_t(update.virtualRealmAddress);
                packet << uint32_t(update.completedEncounters);
                for (uint8_t i = 0; i < 4; ++i)
                    packet << WoWGuid(lastTouched).toGuid128(m_protocol.realmId, m_receiverMapId);
            }
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }

    private:
        /// The Forever client: ticket, sequence, the count of members, 29 bytes, the members and 24 bits, the
        /// fifth is set for a group that left the list. A group that is still listed is sent with its members
        /// and no bit set, a change of its leader or its request has no known layout and is not sent.
        bool writeForever(WorldPacket& packet)
        {
            packet << static_cast<uint32_t>(updates.size());
            for (const auto& update : updates)
            {
                PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, update.listingTicket);
                packet << uint32_t(update.resultId);
                packet << static_cast<uint32_t>(update.isDelisted ? 0 : update.members.size());
                PremadeGroupWire::writeZeroBytes(packet, PremadeGroupWire::FOREVER_UPDATE_BLOCK_SIZE);     // meaning unknown

                if (!update.isDelisted)
                    PremadeGroupWire::writeForeverMembers(packet, m_protocol, m_receiverMapId, update);

                packet.writeBits(uint32_t(0), 4);                       // the first three name parts that follow, none is sent
                packet.writeBit(update.isDelisted ? 1 : 0);
                packet.writeBits(uint32_t(0), 19);                      // meaning unknown
                packet.flushBits();
            }
            return true;
        }
    };
}
