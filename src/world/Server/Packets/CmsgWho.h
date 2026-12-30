/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>
#include <string>
#include <utility>

namespace AscEmu::Packets
{
    class CmsgWho : public ManagedPacket
    {
    public:
        uint32_t min_level;
        uint32_t max_level;
        uint32_t class_mask;
        uint32_t race_mask;
        uint32_t zone_count;
        uint32_t name_count;
        std::string player_name;
        std::string guild_name;

        uint32_t zones[10];
        std::string names[4];

        /// 8.x and later: the number of the request, the answer repeats it
        uint32_t requestId = 0;

        CmsgWho() : CmsgWho(0, 0, 0, 0, 0, 0, "", "")
        {
        }

        CmsgWho(uint32_t min_level, uint32_t max_level, uint32_t class_mask, uint32_t race_mask,
            uint32_t zone_count, uint32_t name_count, std::string chatname, std::string guildname) :
            ManagedPacket(CMSG_WHO, 0),
            min_level(min_level),
            max_level(max_level),
            class_mask(class_mask),
            race_mask(race_mask),
            zone_count(zone_count),
            name_count(name_count),
            player_name(chatname),
            guild_name(guildname)
        {
        }

    private:
        // 12.x: level range, race filter in two parts, class filter, the lengths and flags with the zone count among them,
        // the texts, the words, the zones, the block of the server, then the number of the request, its origin and a flag.
        bool readMidnightLayout(WorldPacket& packet)
        {
            constexpr uint32_t maxZones = 10;
            constexpr uint32_t maxNames = 4;

            packet >> min_level;
            packet >> max_level;
            packet >> race_mask;
            packet.readSkip<int32_t>();                 // second part of the race filter
            packet >> class_mask;

            packet.resetBitPos();
            const uint32_t nameLen = packet.readBits(6);
            const uint32_t surnameLen = packet.readBits(9);
            const uint32_t realmLen = packet.readBits(9);
            const uint32_t guildLen = packet.readBits(7);
            const uint32_t guildRealmLen = packet.readBits(9);
            const uint32_t sentNames = packet.readBits(3);
            packet.readBit();                           // show enemies
            packet.readBit();                           // show arena players
            packet.readBit();                           // exact name
            packet.readBit();                           // the name is compared with the first name only
            const uint32_t sentZones = packet.readBits(6);
            const bool hasServerInfo = packet.readBit();

            player_name = packet.readString(nameLen);
            packet.readString(surnameLen);
            packet.readString(realmLen);
            guild_name = packet.readString(guildLen);
            packet.readString(guildRealmLen);

            for (uint32_t i = 0; i < sentNames && !packet.hadReadFailure(); ++i)
            {
                packet.resetBitPos();
                const uint32_t wordLen = packet.readBits(7);
                std::string word = packet.readString(wordLen);
                if (i < maxNames)
                    names[i] = std::move(word);
            }
            name_count = sentNames < maxNames ? sentNames : maxNames;

            for (uint32_t i = 0; i < sentZones && !packet.hadReadFailure(); ++i)
            {
                uint32_t zone = 0;
                packet >> zone;
                if (i < maxZones)
                    zones[i] = zone;
            }
            zone_count = sentZones < maxZones ? sentZones : maxZones;

            if (hasServerInfo)
            {
                WoWGuid128 requester;
                packet.readSkip<int32_t>();             // faction group
                packet.readSkip<int32_t>();             // locale
                packet.readSkip<uint32_t>();            // realm of the requester
                packet.readSkip<uint32_t>();            // most results
                packet.readSkip(17);                    // district: four numbers and the faction
                packet >> requester;
            }

            packet >> requestId;
            packet.readSkip<uint8_t>();                 // origin
            return !packet.hadReadFailure();
        }

        // 6.x to 11.x: zone count, level range, race and class filter, text lengths and flags, texts, words, zones.
        // The race filter is 32 bit wide on 6.x and 64 bit wide later; from 7.x the words come before the texts.
        // 8.x and later: the number of the request before the zones; 10.x and later: a flag after the zone count
        // and the origin of the request after its number.
        bool readGuid128Layout(WorldPacket& packet)
        {
            constexpr uint32_t maxZones = 10;
            constexpr uint32_t maxNames = 4;

            const uint32_t sentZones = packet.readBits(4);
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
                packet.readBit();                       // sent by an addon

            packet >> min_level;
            packet >> max_level;
            if (!m_protocol.isWoD())
            {
                uint64_t raceFilter = 0;
                packet >> raceFilter;
                race_mask = static_cast<uint32_t>(raceFilter & 0xFFFFFFFF);
            }
            else
            {
                packet >> race_mask;
            }
            packet >> class_mask;

            packet.resetBitPos();
            const uint32_t nameLen = packet.readBits(6);
            const uint32_t realmLen = packet.readBits(9);
            const uint32_t guildLen = packet.readBits(7);
            const uint32_t guildRealmLen = packet.readBits(9);
            const uint32_t sentNames = packet.readBits(3);
            packet.readBit();                           // show enemies
            packet.readBit();                           // show arena players
            packet.readBit();                           // exact name
            const bool hasServerInfo = packet.readBit();

            const auto readTexts = [&]()
            {
                player_name = packet.readString(nameLen);
                packet.readString(realmLen);
                guild_name = packet.readString(guildLen);
                packet.readString(guildRealmLen);
            };

            const auto readWords = [&]()
            {
                for (uint32_t i = 0; i < sentNames && !packet.hadReadFailure(); ++i)
                {
                    packet.resetBitPos();
                    const uint32_t wordLen = packet.readBits(7);
                    std::string word = packet.readString(wordLen);
                    if (i < maxNames)
                        names[i] = std::move(word);
                }
            };

            if (!m_protocol.isWoD())
            {
                readWords();
                readTexts();
            }
            else
            {
                readTexts();
                readWords();
            }
            name_count = sentNames < maxNames ? sentNames : maxNames;

            if (hasServerInfo)
            {
                packet.readSkip<int32_t>();             // faction group
                packet.readSkip<int32_t>();             // locale
                packet.readSkip<uint32_t>();            // realm of the requester
            }

            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_BfA))
                packet >> requestId;
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
                packet.readSkip<uint8_t>();             // origin

            for (uint32_t i = 0; i < sentZones && !packet.hadReadFailure(); ++i)
            {
                uint32_t zone = 0;
                packet >> zone;
                if (i < maxZones)
                    zones[i] = zone;
            }
            zone_count = sentZones < maxZones ? sentZones : maxZones;

            return !packet.hadReadFailure();
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMidnight())
                return readMidnightLayout(packet);

            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return readGuid128Layout(packet);

            if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                packet >> min_level;
                packet >> max_level;
                packet >> player_name;
                packet >> guild_name;
                packet >> race_mask;
                packet >> class_mask;

                packet >> zone_count;

                if (zone_count > 10)
                    return true;

                for (uint32_t i = 0; i < zone_count; ++i)
                    packet >> zones[i];

                packet >> name_count;

                if (name_count > 4)
                    return true;

                for (uint32_t i = 0; i < name_count; ++i)
                    packet >> names[i];
            }
            else
            {
                packet >> min_level;
                packet >> max_level;

                uint8_t playerNameLen = static_cast<uint8_t>(packet.readBits(6));
                uint8_t guildNameLen = static_cast<uint8_t>(packet.readBits(6));

                packet >> race_mask;
                packet >> class_mask;

                zone_count = packet.readBits(4);
                name_count = packet.readBits(3);

                if (zone_count > 10)
                    zone_count = 10;

                if (name_count > 4)
                    name_count = 4;

                for (uint32_t i = 0; i < zone_count; ++i)
                    packet >> zones[i];

                for (uint32_t i = 0; i < name_count; ++i)
                {
                    uint8_t len = static_cast<uint8_t>(packet.readBits(6));
                    names[i] = packet.readString(len);
                }

                player_name = packet.readString(playerNameLen);
                guild_name = packet.readString(guildNameLen);
            }
            return true;
        }
    };
}
