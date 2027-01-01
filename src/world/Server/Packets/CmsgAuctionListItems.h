/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgAuctionListItems : public ManagedPacket
    {
    public:
        WoWGuid guid;

        uint32_t listFrom;
        std::string searchedName;
        uint8_t levelMin;
        uint8_t levelMax;
        uint32_t auctionSlotId;
        uint32_t auctionMainCategory;
        uint32_t auctionSubCategory;
        uint32_t quality;
        uint8_t usable;
        uint8_t getAll;
        uint8_t exactMatch = 0;      //Mop

        CmsgAuctionListItems() : CmsgAuctionListItems(0, 0, "", 0, 0, 0, 0, 0, 0, 0, 0)
        {
        }

        CmsgAuctionListItems(uint64_t guid, uint32_t listFrom, std::string searchedName, uint8_t levelMin, uint8_t levelMax, uint32_t auctionSlotId,
            uint32_t auctionMainCategory, uint32_t auctionSubCategory, uint32_t quality, uint8_t usable, uint8_t getAll) :
            ManagedPacket(CMSG_AUCTION_LIST_ITEMS, 0),
            guid(guid),
            listFrom(listFrom),
            searchedName(searchedName),
            levelMin(levelMin),
            levelMax(levelMax),
            auctionSlotId(auctionSlotId),
            auctionMainCategory(auctionMainCategory),
            auctionSubCategory(auctionSubCategory),
            quality(quality),
            usable(usable),
            getAll(getAll)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // every filter the search does not use stays open
                constexpr uint32_t anyValue = 0xFFFFFFFF;
                WoWGuid128 auctioneerGuid;
                auctionSlotId = anyValue;
                auctionMainCategory = anyValue;
                auctionSubCategory = anyValue;
                getAll = 0;

                packet >> listFrom >> auctioneerGuid >> levelMin >> levelMax;
                guid = WoWGuid::fromGuid128(auctioneerGuid);

                uint8_t sortCount = 0;
                if (m_protocol.isWoD())
                {
                    // 6.x: slot, class, sub class and quality, the count of sort rules, the name, two flags
                    packet >> auctionSlotId >> auctionMainCategory >> auctionSubCategory >> quality >> sortCount;
                    const uint32_t nameLength = packet.readBits(8);
                    searchedName = packet.readString(nameLength);
                    packet.resetBitPos();
                    usable = packet.readBit() ? 1 : 0;
                    exactMatch = packet.readBit() ? 1 : 0;
                }
                else
                {
                    // 7.x: quality, the count of sort rules, the known battle pets, the name, then up to seven item
                    // classes, each with its sub classes and their slot masks. One class with one sub class narrows
                    // the search, a wider choice searches the whole class.
                    uint32_t knownPetsSize = 0;
                    packet >> quality >> sortCount >> knownPetsSize;
                    packet.readSkip<int8_t>();
                    if (knownPetsSize > 1024)
                        return false;

                    packet.readSkip(knownPetsSize);

                    const uint32_t nameLength = packet.readBits(8);
                    searchedName = packet.readString(nameLength);
                    packet.resetBitPos();
                    const uint32_t classCount = packet.readBits(3);
                    usable = packet.readBit() ? 1 : 0;
                    exactMatch = packet.readBit() ? 1 : 0;

                    for (uint32_t i = 0; i < classCount && !packet.hadReadFailure(); ++i)
                    {
                        uint32_t itemClass = 0;
                        packet >> itemClass;
                        packet.resetBitPos();
                        const uint32_t subClassCount = packet.readBits(5);

                        uint32_t firstSubClass = anyValue;
                        for (uint32_t j = 0; j < subClassCount && !packet.hadReadFailure(); ++j)
                        {
                            uint32_t itemSubClass = 0;
                            packet >> itemSubClass;
                            packet.readSkip<uint32_t>();        // mask of slots
                            if (j == 0)
                                firstSubClass = itemSubClass;
                        }

                        if (classCount == 1)
                        {
                            auctionMainCategory = itemClass;
                            if (subClassCount == 1)
                                auctionSubCategory = firstSubClass;
                        }
                    }
                }

                // the sort rules: their size in bytes, then two bytes each; the list is not sorted
                packet.readSkip<uint32_t>();
                packet.readSkip(static_cast<uint32_t>(sortCount) * 2);
                return !packet.hadReadFailure();
            }

            if (m_protocol.expansion < WoW::Expansion::_Cata)
            {
                uint64_t unpacked_guid;
                packet >> unpacked_guid;
                guid.init(unpacked_guid);

                packet >> listFrom;
                packet >> searchedName;
                packet >> levelMin;
                packet >> levelMax;
                packet >> auctionSlotId;
                packet >> auctionMainCategory;
                packet >> auctionSubCategory;
                packet >> quality;
                packet >> usable;
                if (m_protocol.isClassic())
                    return true;

                packet >> getAll;

                // sorting is not implemented yet
                uint8_t sortCount;
                packet >> sortCount;
                for (uint8_t i = 0; i < sortCount; ++i)
                {
                    packet.readSkip<uint8_t>();
                    packet.readSkip<uint8_t>();
                }

                return true;
            }
            else if (m_protocol.isCata())
            {
                uint64_t unpacked_guid;
                packet >> unpacked_guid;
                guid.init(unpacked_guid);

                packet >> listFrom;
                packet >> searchedName;
                packet >> levelMin;
                packet >> levelMax;
                packet >> auctionSlotId;
                packet >> auctionMainCategory;
                packet >> auctionSubCategory;
                packet >> quality;
                packet >> usable;
                packet >> getAll;

                // sorting is not implemented yet
                packet.readSkip<uint8_t>();    // unk

                uint8_t sortCount;
                packet >> sortCount;
                for (uint8_t i = 0; i < sortCount; ++i)
                {
                    packet.readSkip<uint8_t>();
                    packet.readSkip<uint8_t>();
                }

                return true;
            }
            else if (m_protocol.isMop())
            {
                packet >> auctionSlotId;
                packet >> listFrom;
                packet >> auctionMainCategory;
                packet.readSkip<uint8_t>();    // unk

                packet >> levelMax;
                packet >> levelMin;

                packet >> quality;
                packet >> auctionSubCategory;

                // sorting is not implemented yet
                uint8_t sortCount;
                packet >> sortCount;
                for (uint8_t i = 0; i < sortCount; ++i)
                    packet.readSkip<uint8_t>();

                guid[3] = packet.readBit();
                guid[4] = packet.readBit();
                guid[5] = packet.readBit();
                guid[2] = packet.readBit();

                exactMatch = packet.readBit();
                usable = packet.readBit();

                guid[7] = packet.readBit();
                guid[0] = packet.readBit();

                const uint32_t searchStringLen = packet.readBits(8);

                guid[1] = packet.readBit();
                guid[6] = packet.readBit();

                packet.readByteSeq(guid[6]);
                packet.readByteSeq(guid[3]);
                packet.readByteSeq(guid[4]);
                packet.readByteSeq(guid[0]);
                packet.readByteSeq(guid[7]);
                packet.readByteSeq(guid[2]);

                searchedName = packet.readString(searchStringLen);

                packet.readByteSeq(guid[1]);
                packet.readByteSeq(guid[5]);

                return true;
            }

            return false;
        }
    };
}
