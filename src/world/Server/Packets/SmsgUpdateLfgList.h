/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Management/LFG/RaidBrowser.hpp"
#include "WoWGuid.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace AscEmu::Packets
{
    /// The names in the raid browser for one raid. Always the whole list, the client replaces what it shows.
    class SmsgUpdateLfgList : public ManagedPacket
    {
    public:
        struct GroupEntry
        {
            uint64_t guid = 0;
            std::string comment;
            uint64_t instanceId = 0;
        };

        struct PlayerEntry
        {
            RaidBrowserPlayer data;
            std::string comment;
            uint64_t groupGuid = 0;
            bool isGroupLeader = false;
            uint8_t roles = 0;
            uint64_t instanceId = 0;
        };

        uint32_t dungeonType = 0;
        uint32_t dungeonId = 0;
        uint64_t searcherGuid = 0;
        std::vector<GroupEntry> groups;
        std::vector<PlayerEntry> players;

        SmsgUpdateLfgList() : ManagedPacket(SMSG_UPDATE_LFG_LIST, 0)
        {
        }

        /// The clients whose layout is known. The raid browser is off for every other client.
        [[nodiscard]] static bool isSupported(WoW::ClientProtocol const& protocol)
        {
            return protocol.expansion == WoW::Expansion::_WotLK || protocol.expansion == WoW::Expansion::_Cata;
        }

    protected:
        enum UpdateFlags : uint32_t
        {
            FLAG_CHARACTER_INFO = 0x01,
            FLAG_COMMENT = 0x02,
            FLAG_GROUP_LEADER = 0x04,
            FLAG_GROUP_GUID = 0x08,
            FLAG_ROLES = 0x10,
            FLAG_AREA = 0x20,
            FLAG_INSTANCE = 0x80
        };

        static constexpr uint32_t GroupFlags = FLAG_COMMENT | FLAG_ROLES | FLAG_INSTANCE;

        static uint32_t getFlags(PlayerEntry const& entry)
        {
            uint32_t flags = FLAG_CHARACTER_INFO | FLAG_COMMENT | FLAG_ROLES | FLAG_AREA;
            flags |= entry.groupGuid != 0 ? FLAG_GROUP_GUID : FLAG_INSTANCE;
            if (entry.isGroupLeader)
                flags |= FLAG_GROUP_LEADER;
            return flags;
        }

        size_t expectedSize() const override
        {
            return 25 + groups.size() * 48 + players.size() * 160;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!isSupported(m_protocol))
                return false;

            if (m_protocol.isCata())
            {
                serialiseCata(packet);
                return true;
            }

            packet << dungeonType;
            packet << dungeonId;
            packet << uint8_t(0);                       // 1: only the changes, with a list of removed guids in front

            packet << uint32_t(groups.size());
            packet << uint32_t(groups.size());          // how many there are in total
            for (const auto& group : groups)
            {
                packet << group.guid;
                packet << GroupFlags;
                packet << group.comment;
                for (uint8_t i = 0; i < 3; ++i)
                    packet << uint8_t(0);
                packet << group.instanceId;
                packet << uint32_t(0);                  // mask of the bosses that are dead
            }

            packet << uint32_t(players.size());
            packet << uint32_t(players.size());         // how many there are in total
            for (const auto& entry : players)
            {
                const auto& data = entry.data;
                const uint32_t flags = getFlags(entry);

                packet << data.guid;
                packet << flags;

                packet << data.level;
                packet << data.playerClass;
                packet << data.race;
                for (const uint8_t points : data.talents)
                    packet << points;
                packet << data.armor;
                packet << data.spellDamage;
                packet << data.spellHealing;
                packet << data.critMelee;
                packet << data.critRanged;
                packet << data.critSpell;
                packet << data.manaRegen;
                packet << data.manaRegenCombat;
                packet << data.attackPower;
                packet << data.agility;
                packet << data.maxHealth;
                packet << data.maxMana;
                packet << uint32_t(0);                  // gear rating
                packet << data.averageItemLevel;
                packet << data.defense;
                packet << data.dodge;
                packet << data.block;
                packet << data.parry;
                packet << data.haste;
                packet << data.expertise;

                packet << entry.comment;
                if (flags & FLAG_GROUP_LEADER)
                    packet << uint8_t(1);
                if (flags & FLAG_GROUP_GUID)
                    packet << entry.groupGuid;
                packet << entry.roles;
                packet << data.areaId;
                if (flags & FLAG_INSTANCE)
                {
                    packet << entry.instanceId;
                    packet << uint32_t(0);              // mask of the bosses that are dead
                }
            }

            return true;
        }

        void serialiseCata(WorldPacket& packet) const
        {
            const WoWGuid ticket(searcherGuid);

            packet.writeBit(ticket[3]);
            packet.writeBits(static_cast<uint32_t>(groups.size()), 21);
            for (const auto& entry : groups)
            {
                const WoWGuid guid(entry.guid);
                const WoWGuid instance(entry.instanceId);

                packet.writeBit(instance[6]);
                packet.writeBit(guid[3]);
                packet.writeBit(guid[1]);
                packet.writeBits(static_cast<uint32_t>(entry.comment.size()), 9);
                packet.writeBit(instance[0]);
                packet.writeBit(guid[5]);
                packet.writeBit(guid[2]);
                packet.writeBit(instance[1]);
                packet.writeBit(instance[4]);
                packet.writeBit(guid[4]);
                packet.writeBit(instance[7]);
                packet.writeBit(guid[7]);
                packet.writeBit(guid[0]);
                packet.writeBit(instance[3]);
                packet.writeBit(guid[6]);
                packet.writeBit(instance[2]);
                packet.writeBit(instance[5]);
            }

            packet.writeBit(ticket[6]);
            packet.writeBit(false);                     // true: only the changes
            packet.writeBit(ticket[7]);
            packet.writeBit(ticket[5]);
            packet.writeBit(ticket[2]);
            packet.writeBit(ticket[4]);

            packet.writeBits(static_cast<uint32_t>(players.size()), 18);
            for (const auto& entry : players)
            {
                const WoWGuid guid(entry.data.guid);
                const WoWGuid party(entry.groupGuid);
                const WoWGuid instance(entry.instanceId);

                packet.writeBits(static_cast<uint32_t>(entry.comment.size()), 9);
                packet.writeBit(party[3]);
                packet.writeBit(guid[7]);
                packet.writeBit(party[1]);
                packet.writeBit(instance[7]);
                packet.writeBit(instance[4]);
                packet.writeBit(guid[3]);
                packet.writeBit(guid[1]);
                packet.writeBit(instance[6]);
                packet.writeBit(party[2]);
                packet.writeBit(entry.isGroupLeader);
                packet.writeBit(instance[0]);
                packet.writeBit(party[0]);
                packet.writeBit(guid[2]);
                packet.writeBit(party[5]);
                packet.writeBit(instance[3]);
                packet.writeBit(guid[4]);
                packet.writeBit(guid[6]);
                packet.writeBit(instance[5]);
                packet.writeBit(guid[0]);
                packet.writeBit(party[7]);
                packet.writeBit(instance[1]);
                packet.writeBit(party[4]);
                packet.writeBit(party[6]);
                packet.writeBit(instance[2]);
                packet.writeBit(guid[5]);
            }

            packet.writeBits(uint32_t(0), 26);          // guids that are removed, only with the changes
            packet.writeBit(ticket[0]);
            packet.writeBit(ticket[1]);
            packet.flushBits();

            for (const auto& entry : players)
            {
                const auto& data = entry.data;
                const WoWGuid guid(data.guid);
                const WoWGuid party(entry.groupGuid);
                const WoWGuid instance(entry.instanceId);

                packet << uint32_t(data.critRanged);
                packet << uint8_t(data.talents[0]);
                packet << float(0);
                packet.writeByteSeq(party[4]);
                packet.writeByteSeq(instance[5]);
                packet << uint32_t(data.defense);
                packet.writeByteSeq(instance[7]);
                packet.writeString(entry.comment);
                packet.writeByteSeq(instance[4]);
                packet << float(data.manaRegenCombat);
                packet << uint32_t(data.dodge);
                packet << uint8_t(data.level);
                packet << uint32_t(0);
                packet.writeByteSeq(party[6]);
                packet << uint32_t(data.haste);
                packet << uint32_t(data.expertise);
                packet << uint32_t(data.parry);
                packet << uint8_t(data.race);
                packet.writeByteSeq(party[5]);
                packet << float(data.averageItemLevel);
                packet << uint32_t(data.maxHealth);
                packet << uint32_t(data.critSpell);
                packet.writeByteSeq(party[0]);
                packet.writeByteSeq(guid[4]);
                packet.writeByteSeq(party[7]);
                packet << uint32_t(data.armor);
                packet << uint8_t(0);                  // unknown, the desired roles or the status
                packet.writeByteSeq(guid[6]);
                packet.writeByteSeq(party[2]);
                packet << uint8_t(data.talents[1]);
                packet << uint32_t(data.agility);
                packet.writeByteSeq(instance[2]);
                packet << uint8_t(data.talents[2]);
                packet.writeByteSeq(instance[1]);
                packet << uint8_t(data.playerClass);
                packet.writeByteSeq(guid[0]);
                packet.writeByteSeq(party[1]);
                packet.writeByteSeq(guid[7]);
                packet.writeByteSeq(guid[2]);
                packet << uint32_t(data.block);
                packet << float(data.manaRegen);
                packet.writeByteSeq(instance[0]);
                packet << uint8_t(0);                  // unknown, the desired roles or the status
                packet << uint32_t(data.critMelee);
                packet << uint32_t(getFlags(entry));
                packet << uint32_t(data.spellDamage);
                packet.writeByteSeq(instance[6]);
                packet << uint32_t(data.maxMana);
                packet.writeByteSeq(guid[1]);
                packet.writeByteSeq(guid[3]);
                packet << uint32_t(0);
                packet << uint32_t(data.spellHealing);
                packet.writeByteSeq(party[3]);
                packet.writeByteSeq(guid[5]);
                packet.writeByteSeq(instance[3]);
                packet << uint32_t(0);                 // unknown, two of these
                packet << uint32_t(0);
            }

            packet << dungeonId;

            for (const auto& entry : groups)
            {
                const WoWGuid guid(entry.guid);
                const WoWGuid instance(entry.instanceId);

                packet.writeString(entry.comment);
                packet << uint32_t(GroupFlags);
                packet.writeByteSeq(guid[6]);
                packet << uint32_t(0);
                packet.writeByteSeq(instance[6]);
                packet.writeByteSeq(guid[2]);
                packet.writeByteSeq(instance[4]);
                packet << uint8_t(0);
                packet << uint8_t(0);
                packet << uint8_t(0);
                packet.writeByteSeq(guid[4]);
                packet.writeByteSeq(instance[7]);
                packet.writeByteSeq(guid[7]);
                packet.writeByteSeq(guid[3]);
                packet.writeByteSeq(instance[3]);
                packet.writeByteSeq(instance[5]);
                packet.writeByteSeq(instance[0]);
                packet.writeByteSeq(guid[5]);
                packet.writeByteSeq(instance[1]);
                packet.writeByteSeq(guid[1]);
                packet.writeByteSeq(instance[2]);
                packet.writeByteSeq(guid[0]);
            }

            packet.writeByteSeq(ticket[7]);
            packet.writeByteSeq(ticket[1]);
            packet << uint32_t(groups.size());
            packet << uint32_t(3);                      // type of the ticket: dungeon finder
            packet.writeByteSeq(ticket[4]);
            packet.writeByteSeq(ticket[2]);
            packet << uint32_t(0);                      // id of the ticket, not tracked
            packet.writeByteSeq(ticket[6]);
            packet.writeByteSeq(ticket[5]);
            packet << uint32_t(players.size());
            packet << uint32_t(0);                      // time of the ticket, not tracked
            packet.writeByteSeq(ticket[0]);
            packet << dungeonType;
            packet.writeByteSeq(ticket[3]);
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
