/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstddef>
#include <cstdint>
#include <string>

namespace AscEmu::Packets
{
    /// A player searches the listed groups. The lists of activities and guids a 7.x or 8.x client sends after
    /// the search are not read.
    class CmsgLfgListSearch : public ManagedPacket
    {
    public:
        PremadeGroup::SearchRequest search;

        CmsgLfgListSearch() : ManagedPacket(CMSG_LFG_LIST_SEARCH, 1 + 4 + 4 + 4 + 4)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isForever())
                return readForever(packet);

            if (m_protocol.isWoD())
            {
                // 6.2 and later: the length of the search text and a list count as bits, category and group of
                // the activity, two values and a list count, the text
                packet.resetBitPos();
                const uint32_t textLength = packet.readBits(6);
                packet.readBits(7);
                packet.resetBitPos();
                packet >> search.categoryId >> search.subActivityGroupId;
                packet.readSkip<int32_t>();                             // meaning unknown
                packet.readSkip<int32_t>();                             // meaning unknown
                packet.readSkip<int32_t>();
                if (packet.hadReadFailure())
                    return false;

                search.searchText = packet.readString(textLength);
                return !packet.hadReadFailure();
            }

            if (!PremadeGroupWire::hasApplications(m_protocol))
                return false;

            // 7.2.5 and later: the count of search words; every word in three parts, their lengths as bits; then
            // category and group of the activity, the filter and the languages
            packet.resetBitPos();
            const uint32_t wordCount = packet.readBits(5);
            search.searchText.clear();
            for (uint32_t i = 0; i < wordCount; ++i)
            {
                uint32_t partLength[3] = { 0, 0, 0 };
                packet.resetBitPos();
                for (uint32_t& length : partLength)
                    length = packet.readBits(5);
                packet.resetBitPos();
                if (packet.hadReadFailure())
                    return false;

                for (const uint32_t length : partLength)
                {
                    if (length == 0)
                        continue;

                    if (!search.searchText.empty())
                        search.searchText += ' ';
                    search.searchText += packet.readString(length);
                }
            }
            packet.resetBitPos();

            packet >> search.categoryId >> search.subActivityGroupId >> search.filter >> search.languageFilter;
            return !packet.hadReadFailure();
        }

    private:
        /// The search of the Forever client: one byte, the category, 8 bytes, the languages, 12 bytes, the count
        /// of activities, a second count, 6 bytes, the activities. Only a search whose first byte and second
        /// count are 0 has a known layout, every other search is refused: a search text is not read.
        bool readForever(WorldPacket& packet)
        {
            uint8_t textBits = 0;
            uint32_t activityCount = 0;
            uint32_t secondCount = 0;

            packet >> textBits;
            packet >> search.categoryId;
            packet.readSkip(8);                                         // meaning unknown
            packet >> search.languageFilter;
            packet.readSkip(12);                                        // meaning unknown
            packet >> activityCount >> secondCount;
            packet.readSkip(6);                                         // meaning unknown
            if (packet.hadReadFailure() || textBits != 0 || secondCount != 0)
                return false;

            if (packet.remaining() != static_cast<size_t>(activityCount) * sizeof(uint32_t))
                return false;

            search.searchText.clear();
            search.activityIds.clear();
            search.activityIds.reserve(activityCount);
            for (uint32_t i = 0; i < activityCount; ++i)
            {
                uint32_t activityId = 0;
                packet >> activityId;
                search.activityIds.push_back(activityId);
            }

            return !packet.hadReadFailure();
        }
    };
}
