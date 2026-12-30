/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Management/Group.h"
#include <cstdint>
#include <string>
#include <vector>

namespace AscEmu::Packets
{
    // A single other-member entry as seen from the perspective of the recipient (i.e. the
    // recipient itself is never included - see SmsgGroupList::requesterSubGroup/requesterFlags
    // for the recipient's own data).
    struct SmsgGroupListMember
    {
        std::string name;
        uint64_t guid = 0;
        bool isOnline = false;
        uint8_t subGroup = 0;
        uint8_t flags = 0;
        uint8_t roles = 0;
        uint8_t playerClass = 0;

        /// 9.x and later list the side of every member
        bool isHorde = false;
    };

    class SmsgGroupList : public ManagedPacket
    {
    public:
        bool sendEmptyList;

        // Full member-list fields (used when sendEmptyList == false). This packet is
        // personalized per recipient (Group::Update in Management/Group.cpp builds and sends
        // one instance per online group member), so requesterSubGroup/requesterFlags reflect
        // the recipient rather than a fixed value.
        uint8_t groupType = 0;
        uint8_t requesterSubGroup = 0;
        uint8_t requesterFlags = 0;
        bool isBattlegroundGroup = false;
        bool isLfgGroup = false;
        uint8_t lfgState = 0;
        uint32_t lfgDungeon = 0;
        uint64_t groupGuid = 0;
        uint32_t updateCounter = 0;
        uint32_t memberCount = 0;
        std::vector<SmsgGroupListMember> members;
        bool hasLeader = false;

        /// 9.x and later list the side of the leader
        bool leaderIsHorde = false;
        uint64_t leaderGuid = 0;
        uint8_t lootMethod = 0;
        bool hasLooter = false;
        uint64_t looterGuid = 0;
        uint8_t lootThreshold = 0;
        uint8_t difficulty = 0;
        uint8_t raidDifficulty = 0;

        // Mop-only: the recipient's own index among the members of their own subgroup
        // (used for client-side party frame layout; not meaningful pre-Mop).
        uint32_t groupPosition = 0;

        // 6.x and 7.x list every member of the group, the receiver included
        SmsgGroupListMember requester;

        SmsgGroupList(bool sendEmptyList = true) :
            ManagedPacket(SMSG_GROUP_LIST, 28),
            sendEmptyList(sendEmptyList)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            if (sendEmptyList)
                return m_minimum_size;

            return 50 + (members.size() + 1) * 20;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_BfA))
            {
                return internalSerialiseFromBfA(packet);
            }
            else if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                return internalSerialiseGuid128(packet);
            }
            else if (m_protocol.isMop())
            {
                return internalSerialiseMop(packet);
            }
            else if (m_protocol.isClassic())
            {
                if (sendEmptyList)
                {
                    packet << uint8_t(0) << uint8_t(0) << uint32_t(0) << uint64_t(0);
                    return true;
                }

                // party or raid, the sub group and the assistant share one byte
                const auto toClassicFlags = [](uint8_t subGroup, uint8_t flags) -> uint8_t
                {
                    return subGroup | ((flags & 0x1) ? 0x80 : 0);
                };

                packet << uint8_t(groupType & 0x2 ? 1 : 0);
                packet << toClassicFlags(requesterSubGroup, requesterFlags);
                packet << uint32_t(members.size());

                for (const auto& member : members)
                {
                    packet << member.name;
                    packet << member.guid;
                    packet << uint8_t(member.isOnline ? 1 : 0);
                    packet << toClassicFlags(member.subGroup, member.flags);
                }

                packet << uint64_t(hasLeader ? leaderGuid : 0);
                if (!members.empty())
                {
                    packet << lootMethod;
                    packet << uint64_t(hasLooter ? looterGuid : 0);
                    packet << lootThreshold;
                }

                return true;
            }
            else if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                if (sendEmptyList)
                {
                    if (m_protocol.expansion <= WoW::Expansion::_TBC)
                    {
                        packet << uint64_t(0) << uint64_t(0) << uint64_t(0);
                    }

                    if (m_protocol.expansion > WoW::Expansion::_TBC)
                    {
                        packet << uint8_t(0x10) << uint8_t(0) << uint8_t(0) << uint8_t(0);
                        packet << uint64_t(0) << uint32_t(0) << uint32_t(0) << uint64_t(0);
                    }

                    return true;
                }

                packet << groupType;
                packet << requesterSubGroup;
                packet << requesterFlags;

                // if the leader is in a BG, then the group is a BG group
                packet << uint8_t(isBattlegroundGroup ? 1 : 0);

                if (isLfgGroup)
                {
                    packet << lfgState;
                    packet << lfgDungeon;

                    if (m_protocol.expansion >= WoW::Expansion::_Cata)
                        packet << uint8_t(0); // unk
                }

                packet << groupGuid;          // Group guid
                packet << updateCounter;      // 3.3 - increments every time a group list update is being sent to client
                packet << memberCount;        // we don't include self

                for (const auto& member : members)
                {
                    packet << member.name;
                    packet << member.guid;
                    packet << uint8_t(member.isOnline ? 1 : 0);
                    packet << member.subGroup;
                    packet << member.flags;
                    packet << member.roles;   // Player roles
                }

                if (hasLeader)
                    packet << leaderGuid;
                else
                    packet << uint64_t(0);

                packet << lootMethod;

                if (hasLooter)
                    packet << looterGuid;
                else
                    packet << uint64_t(0);

                packet << lootThreshold;
                packet << difficulty;
                packet << raidDifficulty;
                packet << uint8_t(0);   // 3.3 - unk

                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }

    private:
        void writeGuid128Member(WorldPacket& packet, const SmsgGroupListMember& member) const
        {
            // name length, 7.x a flag for a member from the social queue, guid, status, subgroup, flags, roles, class, name
            constexpr uint8_t statusOnline = 0x01;
            constexpr uint8_t statusPvp = 0x02;

            const auto nameLength = static_cast<uint32_t>(member.name.size() > 63 ? 63 : member.name.size());
            packet.writeBits(nameLength, 6);
            if (m_protocol.isLegion())
                packet.writeBit(false);
            packet.flushBits();

            packet << WoWGuid128::realmSpecific(HighGuid128::Player, m_protocol.realmId, WoWGuid(member.guid).getLowGuid());
            packet << static_cast<uint8_t>(member.isOnline ? (statusOnline | (isBattlegroundGroup ? statusPvp : 0)) : 0);
            packet << member.subGroup;
            packet << member.flags;
            packet << member.roles;
            packet << member.playerClass;
            packet.append(reinterpret_cast<const uint8_t*>(member.name.data()), nameLength);
        }

        bool internalSerialiseGuid128(WorldPacket& packet)
        {
            // the group type flags and the mark of a formed group change places and width between 6.x and 7.x;
            // then the index of the receiver in the list, group, update counter, leader and the members.
            // 6.x: members, three flags, group finder, loot and difficulty; 7.x: three flags, members, loot, difficulty, group finder
            const bool hasGroup = !sendEmptyList;
            const bool hasLfg = hasGroup && isLfgGroup;

            if (m_protocol.isWoD())
            {
                packet << groupType;
                packet << uint8_t(0);                                   // party index
                packet << uint8_t(hasGroup ? 1 : 0);
            }
            else
            {
                packet << uint16_t(groupType);
                packet << uint8_t(0);                                   // party index
                packet << uint8_t(hasGroup ? 1 : 0);
            }

            packet << int32_t(hasGroup ? 0 : -1);                       // the receiver is the first member
            packet << (hasGroup ? WoWGuid128::global(HighGuid128::Party, groupGuid) : WoWGuid128());
            packet << updateCounter;
            packet << (hasGroup && hasLeader ? WoWGuid128::realmSpecific(HighGuid128::Player, m_protocol.realmId, WoWGuid(leaderGuid).getLowGuid()) : WoWGuid128());
            packet << static_cast<uint32_t>(hasGroup ? members.size() + 1 : 0);

            if (m_protocol.isWoD() && hasGroup)
            {
                writeGuid128Member(packet, requester);
                for (const auto& member : members)
                    writeGuid128Member(packet, member);
            }

            packet.writeBit(hasLfg);
            packet.writeBit(hasGroup);                                  // loot settings
            packet.writeBit(hasGroup);                                  // difficulty settings
            packet.flushBits();

            if (m_protocol.isLegion() && hasGroup)
            {
                writeGuid128Member(packet, requester);
                for (const auto& member : members)
                    writeGuid128Member(packet, member);
            }

            if (m_protocol.isWoD() && hasLfg)
                writeGuid128LfgInfo(packet);

            if (hasGroup)
            {
                packet << lootMethod;
                packet << (hasLooter ? WoWGuid128::realmSpecific(HighGuid128::Player, m_protocol.realmId, WoWGuid(looterGuid).getLowGuid()) : WoWGuid128());
                packet << lootThreshold;

                packet << uint32_t(difficulty);
                packet << uint32_t(raidDifficulty);
                packet << uint32_t(0);                                  // difficulty of an old raid
            }

            if (m_protocol.isLegion() && hasLfg)
                writeGuid128LfgInfo(packet);

            return true;
        }

        /// The faction groups a player of that side belongs to: the group of all players and the group of the side.
        static uint8_t factionGroupOf(bool isHorde)
        {
            constexpr uint8_t playerGroup = 0x01;
            constexpr uint8_t allianceGroup = 0x02;
            constexpr uint8_t hordeGroup = 0x04;
            return static_cast<uint8_t>(playerGroup | (isHorde ? hordeGroup : allianceGroup));
        }

        /// One member as 8.x and later list it. 9.x replaces the status by a flag for a member that is online and adds the faction,
        /// 11.x and 12.x add the record of a member that left runs early, 12.x the roles the member asked for.
        void writeMemberFromBfA(WorldPacket& packet, const SmsgGroupListMember& member) const
        {
            constexpr uint8_t statusOnline = 0x01;
            constexpr uint8_t statusPvp = 0x02;

            const bool fromShadowlands = m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands);
            const bool fromWarWithin = m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin);
            const bool midnight = m_protocol.isMidnight();

            const auto writeLeaverRecord = [&]()
            {
                packet << WoWGuid128();                                 // account
                packet << float(0.0f);                                  // score
                packet << uint32_t(0);                                  // season
                packet << uint32_t(0);                                  // runs left
                packet << uint32_t(0);                                  // runs finished
                packet << int32_t(0);                                   // finished in a row
                packet << int64_t(0);                                   // last penalty
                packet << int64_t(0);                                   // end of the penalty
                packet << int32_t(0);
                packet.writeBit(false);                                 // marked as a leaver
                packet.flushBits();
            };

            const auto nameLength = static_cast<uint32_t>(member.name.size() > 63 ? 63 : member.name.size());
            packet.writeBits(nameLength, 6);
            packet.writeBits(1, midnight ? size_t(9) : size_t(6));      // no voice state: the length counts its end mark
            if (midnight)
            {
                packet.writeBit(member.isOnline);
                packet.writeBit(false);                                 // from the social queue
                packet.writeBit(false);                                 // voice chat silenced
                packet.writeBit(false);                                 // in voice chat
            }
            else if (fromShadowlands)
            {
                packet.writeBit(member.isOnline);
                packet.writeBit(false);                                 // voice chat silenced
                packet.writeBit(false);                                 // from the social queue
            }
            else
            {
                packet.writeBit(false);                                 // from the social queue
                packet.writeBit(false);                                 // voice chat silenced
            }
            packet.flushBits();

            if (fromWarWithin && !midnight)
                writeLeaverRecord();

            packet << WoWGuid128::realmSpecific(HighGuid128::Player, m_protocol.realmId, WoWGuid(member.guid).getLowGuid());
            if (!fromShadowlands)
                packet << static_cast<uint8_t>(member.isOnline ? (statusOnline | (isBattlegroundGroup ? statusPvp : 0)) : 0);
            packet << member.subGroup;
            packet << member.flags;
            packet << member.roles;
            if (midnight)
                packet << uint8_t(0);                                   // roles asked for
            packet << member.playerClass;
            if (fromShadowlands)
                packet << factionGroupOf(member.isHorde);
            if (midnight)
                writeLeaverRecord();

            packet.append(reinterpret_cast<const uint8_t*>(member.name.data()), nameLength);
        }

        /// The group as 8.x and later list it: the head, the members, and the blocks of loot, difficulty and group finder.
        /// 9.x adds the faction of the leader, 11.x the ping restriction and a block for a challenge run,
        /// 12.x voice fields, the members before the flags and another order of the blocks.
        bool internalSerialiseFromBfA(WorldPacket& packet)
        {
            const bool hasGroup = !sendEmptyList;
            const bool hasLfg = hasGroup && isLfgGroup;
            const bool fromShadowlands = m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands);
            const bool fromWarWithin = m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin);
            const bool midnight = m_protocol.isMidnight();

            const auto writeMembers = [&]()
            {
                if (!hasGroup)
                    return;

                writeMemberFromBfA(packet, requester);
                for (const auto& member : members)
                    writeMemberFromBfA(packet, member);
            };

            const auto writeLootAndDifficulty = [&]()
            {
                if (!hasGroup)
                    return;

                packet << lootMethod;
                packet << (hasLooter ? WoWGuid128::realmSpecific(HighGuid128::Player, m_protocol.realmId, WoWGuid(looterGuid).getLowGuid()) : WoWGuid128());
                packet << lootThreshold;

                if (midnight)
                {
                    packet << int16_t(difficulty);
                    packet << int16_t(raidDifficulty);
                    packet << int16_t(0);                               // difficulty of an old raid
                }
                else
                {
                    packet << uint32_t(difficulty);
                    packet << uint32_t(raidDifficulty);
                    packet << uint32_t(0);                              // difficulty of an old raid
                }
            };

            const auto writeLfg = [&]()
            {
                if (!hasLfg)
                    return;

                // 11.x and later: the dungeon before the state
                if (fromWarWithin)
                {
                    packet << lfgDungeon;
                    packet << lfgState;
                }
                else
                {
                    packet << lfgState;
                    packet << lfgDungeon;
                }

                packet << uint32_t(0);                                  // random dungeon
                packet << uint8_t(0);                                   // partly cleared
                packet << float(0.0f);                                  // gear difference
                packet << uint8_t(0);                                   // strangers
                packet << uint8_t(0);                                   // kick votes
                packet << uint8_t(0);                                   // kicks
                packet.writeBit(false);                                 // aborted
                packet.writeBit(false);                                 // first reward
                packet.flushBits();
            };

            packet << uint16_t(groupType);
            packet << uint8_t(0);                                       // party index
            packet << uint8_t(hasGroup ? 1 : 0);
            packet << int32_t(hasGroup ? 0 : -1);                       // the receiver is the first member
            packet << (hasGroup ? WoWGuid128::global(HighGuid128::Party, groupGuid) : WoWGuid128());
            packet << updateCounter;
            if (midnight)
                packet << int8_t(0);                                    // voice mode
            packet << (hasGroup && hasLeader ? WoWGuid128::realmSpecific(HighGuid128::Player, m_protocol.realmId, WoWGuid(leaderGuid).getLowGuid()) : WoWGuid128());
            if (fromShadowlands)
                packet << (hasGroup && hasLeader ? factionGroupOf(leaderIsHorde) : uint8_t(0));
            if (fromWarWithin)
                packet << int32_t(0);                                   // ping restriction
            if (midnight)
                packet << uint64_t(0);                                  // voice lobby
            packet << static_cast<uint32_t>(hasGroup ? members.size() + 1 : 0);

            if (midnight)
                writeMembers();

            if (fromWarWithin)
                packet.writeBit(false);                                 // no challenge run
            packet.writeBit(hasLfg);
            packet.writeBit(hasGroup);                                  // loot settings
            packet.writeBit(hasGroup);                                  // difficulty settings
            packet.flushBits();

            if (midnight)
            {
                writeLfg();
                writeLootAndDifficulty();
            }
            else
            {
                writeMembers();
                writeLootAndDifficulty();
                writeLfg();
            }

            return true;
        }

        void writeGuid128LfgInfo(WorldPacket& packet) const
        {
            packet << lfgState;
            packet << lfgDungeon;
            packet << uint32_t(0);                                      // random dungeon
            packet << uint8_t(0);                                       // partly cleared
            packet << float(0.0f);                                      // gear difference
            packet << uint8_t(0);                                       // strangers
            packet << uint8_t(0);                                       // kick votes
            packet << uint8_t(0);                                       // kicks
            packet.writeBit(false);                                     // aborted
            packet.writeBit(false);                                     // first reward
            packet.flushBits();
        }

        // Mirrors the reference Mop packet layout call-for-call, including its constant
        // true/false flags for the dungeon/raid-difficulty, loot-mode and isLFG bit fields -
        // the reference itself never varies those per-packet, so this does not either.
        bool internalSerialiseMop(WorldPacket& packet)
        {
            const WoWGuid mopGroupGuid = groupGuid;

            if (sendEmptyList)
            {
                const WoWGuid mopLeaderGuid = uint64_t(0);

                packet.writeBit(mopGroupGuid[0]);
                packet.writeBit(mopLeaderGuid[7]);
                packet.writeBit(mopLeaderGuid[1]);
                packet.writeBit(0);                    // has dungeon/raid difficulty
                packet.writeBit(mopGroupGuid[7]);
                packet.writeBit(mopLeaderGuid[6]);
                packet.writeBit(mopLeaderGuid[5]);
                packet.writeBits(0, 21);                // member count
                packet.writeBit(mopLeaderGuid[3]);
                packet.writeBit(mopLeaderGuid[0]);
                packet.writeBit(0);                    // has loot mode
                packet.writeBit(mopGroupGuid[5]);
                packet.writeBit(mopGroupGuid[2]);
                packet.writeBit(mopGroupGuid[4]);
                packet.writeBit(mopGroupGuid[1]);
                packet.writeBit(0);                    // isLFG
                packet.writeBit(mopLeaderGuid[2]);
                packet.writeBit(mopGroupGuid[6]);
                packet.writeBit(mopLeaderGuid[4]);
                packet.writeBit(mopGroupGuid[3]);
                packet.flushBits();

                packet.writeByteSeq(mopLeaderGuid[0]);
                packet.writeByteSeq(mopGroupGuid[1]);
                packet.writeByteSeq(mopLeaderGuid[4]);
                packet.writeByteSeq(mopLeaderGuid[2]);
                packet.writeByteSeq(mopGroupGuid[6]);
                packet.writeByteSeq(mopGroupGuid[4]);
                packet << uint8_t(0x10);
                packet << uint8_t(0);
                packet << int32_t(-1);
                packet.writeByteSeq(mopGroupGuid[7]);
                packet.writeByteSeq(mopLeaderGuid[3]);
                packet.writeByteSeq(mopLeaderGuid[1]);
                packet << uint32_t(updateCounter);
                packet.writeByteSeq(mopGroupGuid[0]);
                packet.writeByteSeq(mopGroupGuid[2]);
                packet.writeByteSeq(mopGroupGuid[5]);
                packet.writeByteSeq(mopGroupGuid[3]);
                packet.writeByteSeq(mopLeaderGuid[7]);
                packet << uint8_t(0);
                packet.writeByteSeq(mopLeaderGuid[5]);
                packet.writeByteSeq(mopLeaderGuid[6]);

                return true;
            }

            const WoWGuid mopLeaderGuid = leaderGuid;
            const WoWGuid mopLooterGuid = looterGuid;

            packet.writeBit(mopGroupGuid[0]);
            packet.writeBit(mopLeaderGuid[7]);
            packet.writeBit(mopLeaderGuid[1]);
            packet.writeBit(1);                        // has dungeon/raid difficulty
            packet.writeBit(mopGroupGuid[7]);
            packet.writeBit(mopLeaderGuid[6]);
            packet.writeBit(mopLeaderGuid[5]);
            packet.writeBits(members.size(), 21);

            ByteBuffer memberData;
            for (const auto& member : members)
            {
                const WoWGuid memberGuid = member.guid;

                packet.writeBit(memberGuid[1]);
                packet.writeBit(memberGuid[2]);
                packet.writeBit(memberGuid[5]);
                packet.writeBit(memberGuid[6]);
                packet.writeBits(member.name.size(), 6);
                packet.writeBit(memberGuid[7]);
                packet.writeBit(memberGuid[3]);
                packet.writeBit(memberGuid[0]);
                packet.writeBit(memberGuid[4]);

                uint8_t onlineState = member.isOnline ? MEMBER_STATUS_ONLINE : MEMBER_STATUS_OFFLINE;
                if (isBattlegroundGroup)
                    onlineState |= MEMBER_STATUS_PVP;

                memberData.writeByteSeq(memberGuid[6]);
                memberData.writeByteSeq(memberGuid[3]);
                memberData << uint8_t(member.roles);
                memberData << uint8_t(onlineState);
                memberData.writeByteSeq(memberGuid[7]);
                memberData.writeByteSeq(memberGuid[4]);
                memberData.writeByteSeq(memberGuid[1]);
                memberData.writeString(member.name);
                memberData.writeByteSeq(memberGuid[5]);
                memberData.writeByteSeq(memberGuid[2]);
                memberData << uint8_t(member.subGroup);
                memberData.writeByteSeq(memberGuid[0]);
                memberData << uint8_t(member.flags);
            }

            packet.writeBit(mopLeaderGuid[3]);
            packet.writeBit(mopLeaderGuid[0]);
            packet.writeBit(1);                        // has loot mode
            packet.writeBit(mopGroupGuid[5]);

            packet.writeBit(mopLooterGuid[6]);
            packet.writeBit(mopLooterGuid[4]);
            packet.writeBit(mopLooterGuid[5]);
            packet.writeBit(mopLooterGuid[2]);
            packet.writeBit(mopLooterGuid[1]);
            packet.writeBit(mopLooterGuid[0]);
            packet.writeBit(mopLooterGuid[7]);
            packet.writeBit(mopLooterGuid[3]);

            packet.writeBit(mopGroupGuid[2]);
            packet.writeBit(mopGroupGuid[4]);
            packet.writeBit(mopGroupGuid[1]);
            packet.writeBit(0);                        // isLFG
            packet.writeBit(mopLeaderGuid[2]);
            packet.writeBit(mopGroupGuid[6]);

            packet.writeBit(mopLeaderGuid[4]);
            packet.writeBit(mopGroupGuid[3]);
            packet.flushBits();

            packet.writeByteSeq(mopLeaderGuid[0]);

            packet << uint32_t(raidDifficulty);
            packet << uint32_t(difficulty);

            packet.append(memberData);
            packet.writeByteSeq(mopGroupGuid[1]);

            packet.writeByteSeq(mopLeaderGuid[4]);
            packet.writeByteSeq(mopLeaderGuid[2]);

            packet << uint8_t(lootMethod);
            packet.writeByteSeq(mopLooterGuid[0]);
            packet.writeByteSeq(mopLooterGuid[5]);
            packet.writeByteSeq(mopLooterGuid[4]);
            packet.writeByteSeq(mopLooterGuid[3]);
            packet.writeByteSeq(mopLooterGuid[2]);
            packet << uint8_t(lootThreshold);
            packet.writeByteSeq(mopLooterGuid[7]);
            packet.writeByteSeq(mopLooterGuid[1]);
            packet.writeByteSeq(mopLooterGuid[6]);

            packet.writeByteSeq(mopGroupGuid[6]);
            packet.writeByteSeq(mopGroupGuid[4]);
            packet << uint8_t(groupType);
            packet << uint8_t(0);
            packet << uint32_t(groupPosition);
            packet.writeByteSeq(mopGroupGuid[7]);
            packet.writeByteSeq(mopLeaderGuid[3]);
            packet.writeByteSeq(mopLeaderGuid[1]);
            packet << uint32_t(updateCounter);
            packet.writeByteSeq(mopGroupGuid[0]);
            packet.writeByteSeq(mopGroupGuid[2]);
            packet.writeByteSeq(mopGroupGuid[5]);
            packet.writeByteSeq(mopGroupGuid[3]);
            packet.writeByteSeq(mopLeaderGuid[7]);
            packet << uint8_t(0);
            packet.writeByteSeq(mopLeaderGuid[5]);
            packet.writeByteSeq(mopLeaderGuid[6]);

            return true;
        }
    };
}
