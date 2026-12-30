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
    /// The groups a search in the group list found: the count of own applications, then the groups. The default
    /// constructor makes the answer of a search that found nothing.
    class SmsgLfgListSearchResults : public ManagedPacket
    {
    public:
        std::vector<PremadeGroup::SearchResult> results;
        uint16_t applicationsCount = 0;

        SmsgLfgListSearchResults() : SmsgLfgListSearchResults(std::vector<PremadeGroup::SearchResult>{}, 0)
        {
        }

        SmsgLfgListSearchResults(std::vector<PremadeGroup::SearchResult> results, uint16_t applicationsCount) :
            ManagedPacket(SMSG_LFG_LIST_SEARCH_RESULTS, 6),
            results(std::move(results)),
            applicationsCount(applicationsCount)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            size_t size = 6;
            for (const auto& result : results)
                size += m_protocol.isForever() ? PremadeGroupWire::foreverSearchResultSize(result) : PremadeGroupWire::searchResultSize(result);
            return size;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isForever())
            {
                // the Forever client: the count of the groups twice, then the groups
                packet << static_cast<uint16_t>(results.size());
                packet << static_cast<uint32_t>(results.size());
                for (const auto& result : results)
                    PremadeGroupWire::writeForeverSearchResult(packet, m_protocol, m_receiverMapId, result);
                return true;
            }

            if (!PremadeGroupWire::hasListingRequest(m_protocol))
                return false;

            packet << uint16_t(applicationsCount);
            packet << static_cast<uint32_t>(results.size());
            for (const auto& result : results)
                PremadeGroupWire::writeSearchResult(packet, m_protocol, m_receiverMapId, result);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
