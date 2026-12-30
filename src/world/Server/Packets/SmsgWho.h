/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>
#include <string>
#include <vector>

namespace AscEmu::Packets
{
    struct WhoPlayerEntry
    {
        uint64_t guid = 0;
        std::string name;
        std::string guildName;
        uint32_t level = 0;
        uint32_t classId = 0;
        uint32_t raceId = 0;
        uint8_t gender = 0;
        uint32_t zoneId = 0;
        uint32_t accountId = 0;
        uint32_t guildId = 0;
        bool isGameMaster = false;
    };

    class SmsgWho : public ManagedPacket
    {
    public:
        std::vector<WhoPlayerEntry> players;

        SmsgWho() : SmsgWho(std::vector<WhoPlayerEntry>{})
        {
        }

        SmsgWho(std::vector<WhoPlayerEntry> players) :
            ManagedPacket(SMSG_WHO, 0),
            players(std::move(players))
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return 8 + players.size() * 40;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // 6 bit count; per player the name block of the name query, guild, guild realm, zone, guild name and the GM flag
                constexpr size_t maxEntries = 63;
                const size_t count = players.size() < maxEntries ? players.size() : maxEntries;

                packet.writeBits(static_cast<uint32_t>(count), 6);
                packet.flushBits();

                for (size_t i = 0; i < count; ++i)
                {
                    const WhoPlayerEntry& player = players[i];

                    packet.writeBit(false);             // deleted
                    packet.writeBits(static_cast<uint32_t>(player.name.length()), 6);
                    for (uint8_t declined = 0; declined < 5; ++declined)
                        packet.writeBits(0, 7);
                    packet.flushBits();

                    packet << WoWGuid128::global(HighGuid128::WowAccount, player.accountId);
                    packet << WoWGuid128::global(HighGuid128::BNetAccount, player.accountId);
                    packet << WoWGuid(player.guid).toGuid128(m_protocol.realmId, 0);
                    packet << uint32_t(m_protocol.getVirtualRealmAddress());
                    packet << static_cast<uint8_t>(player.raceId);
                    packet << player.gender;
                    packet << static_cast<uint8_t>(player.classId);
                    packet << static_cast<uint8_t>(player.level);
                    packet.writeString(player.name);

                    if (player.guildId != 0)
                        packet << WoWGuid128::realmSpecific(HighGuid128::Guild, m_protocol.realmId, player.guildId);
                    else
                        packet << WoWGuid128();
                    packet << uint32_t(m_protocol.getVirtualRealmAddress());
                    packet << player.zoneId;

                    packet.writeBits(static_cast<uint32_t>(player.guildName.length()), 7);
                    packet.writeBit(player.isGameMaster);
                    packet.flushBits();
                    packet.writeString(player.guildName);
                }

                return true;
            }

            if (m_protocol.isMop())
            {
                const uint32_t count = static_cast<uint32_t>(players.size());

                packet << uint32_t(count);
                packet << uint32_t(count);

                //////////////////////////////////////////////////////////////////////////////////////////
                // Bit part
                for (const auto& player : players)
                {
                    WoWGuid guid = player.guid;

                    packet.writeBits(player.name.length(), 6);
                    packet.writeBits(player.guildName.length(), 6);

                    packet.writeBit(guid[3]);
                    packet.writeBit(guid[7]);
                    packet.writeBit(guid[2]);
                    packet.writeBit(guid[0]);
                    packet.writeBit(guid[1]);
                    packet.writeBit(guid[5]);
                    packet.writeBit(guid[6]);
                    packet.writeBit(guid[4]);
                }
                packet.flushBits();

                //////////////////////////////////////////////////////////////////////////////////////////
                // Data part
                for (const auto& player : players)
                {
                    WoWGuid guid = player.guid;

                    packet.writeByteSeq(guid[1]);
                    packet.writeByteSeq(guid[7]);
                    packet.writeByteSeq(guid[2]);
                    packet.writeByteSeq(guid[4]);
                    packet.writeByteSeq(guid[5]);
                    packet.writeByteSeq(guid[0]);
                    packet.writeByteSeq(guid[3]);
                    packet.writeByteSeq(guid[6]);

                    packet << uint32_t(0);

                    packet.append(player.name.c_str(), player.name.length());
                    packet.append(player.guildName.c_str(), player.guildName.length());

                    packet << uint32_t(player.level);
                    packet << uint32_t(player.classId);
                    packet << uint32_t(player.raceId);
                    packet << uint8_t(player.gender);
                    packet << uint32_t(player.zoneId);
                }

                return true;
            }
            else if (m_protocol.expansion <= WoW::Expansion::_Cata)
            {
                packet << uint64_t(0); // placeholder, patched below

                for (const auto& player : players)
                {
                    packet << player.name.c_str();

                    if (!player.guildName.empty())
                        packet << player.guildName.c_str();
                    else
                        packet << uint8_t(0);

                    packet << uint32_t(player.level);
                    packet << uint32_t(player.classId);
                    packet << uint32_t(player.raceId);
                    if (!m_protocol.isClassic())
                        packet << uint8_t(player.gender);
                    packet << uint32_t(player.zoneId);
                }

                const uint32_t count = static_cast<uint32_t>(players.size());
                packet.wpos(0);
                packet << count;
                packet << count;

                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
