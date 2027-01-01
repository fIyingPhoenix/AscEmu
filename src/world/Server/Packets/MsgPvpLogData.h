/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BattlegroundPacketCommon.h"
#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    class MsgPvpLogData : public ManagedPacket
    {
    public:
        PvpLogDataInput input;

        MsgPvpLogData() : MsgPvpLogData(PvpLogDataInput{})
        {
        }

        explicit MsgPvpLogData(PvpLogDataInput input) :
            ManagedPacket(MSG_PVP_LOG_DATA, 0),
            input(std::move(input))
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return 10 * input.players.size() + 50;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            // Team ids are fixed protocol constants (0 = Alliance, 1 = Horde), not something AscEmu
            // needs a header dependency for.
            constexpr uint8_t hordeTeamId = 1;

            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_BfA))
            {
                // 8.x and later: the score board has a message of its own, without the winner. A flag for the
                // ratings, the count of players, the players of each team, then every player: guid, kills
                // (11.x and later: the team here), damage, healing, the count of map values, specialisation,
                // gender, race, class, creature, honor level (9.x and later: role), the flags and the honor block.
                // The server keeps the map values without the ids this layout asks for, none are sent.
                if (m_protocol.isForever())
                    return false;

                const bool hasTeamValue = m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin);
                const bool hasRole = m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands);
                const bool hasShortGender = m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight);

                packet.setOpcode(SMSG_PVP_MATCH_STATISTICS);

                int8_t teamCount[2] = { 0, 0 };
                for (const auto& p : input.players)
                {
                    if (p.bgTeam < 2 && teamCount[p.bgTeam] < 127)
                        ++teamCount[p.bgTeam];
                }

                packet.writeBit(false);                                 // ratings
                packet.flushBits();
                packet << static_cast<uint32_t>(input.players.size());
                packet << teamCount[0] << teamCount[1];

                for (const auto& p : input.players)
                {
                    packet << WoWGuid(p.guid).toGuid128(m_protocol.realmId, m_receiverMapId);
                    packet << p.killingBlows;
                    if (hasTeamValue)
                        packet << int32_t(p.bgTeam == hordeTeamId ? 1 : 0);
                    packet << p.damageDone;
                    packet << p.healingDone;
                    packet << uint32_t(0);                              // map values
                    packet << int32_t(0);                               // specialisation

                    if (hasShortGender)
                        packet << static_cast<int8_t>(p.gender);
                    else
                        packet << int32_t(p.gender);

                    if (hasTeamValue)
                        packet << static_cast<int8_t>(p.race) << static_cast<int8_t>(p.playerClass);
                    else
                        packet << int32_t(p.race) << int32_t(p.playerClass);

                    packet << int32_t(0);                               // creature
                    packet << int32_t(0);                               // honor level
                    if (hasRole)
                        packet << int32_t(0);

                    if (!hasTeamValue)
                        packet.writeBit(p.bgTeam == hordeTeamId);
                    packet.writeBit(true);                              // in the battleground
                    packet.writeBit(!input.isArena);                    // honor block
                    packet.writeBit(false);                             // rating before the match
                    packet.writeBit(false);                             // rating change
                    packet.writeBit(false);                             // matchmaking value before the match
                    packet.writeBit(false);                             // matchmaking value change
                    if (hasShortGender)
                        packet.writeBit(false);                         // matchmaking value after the match
                    packet.flushBits();

                    if (!input.isArena)
                    {
                        packet << p.honorableKills;
                        packet << p.deaths;
                        packet << p.bonusHonor;
                    }
                }
                return true;
            }

            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // flags for ratings and winner, the count of players, the players of each team, the winner, then
                // every player: guid, kills, damage, healing, the count of map values, specialisation, race
                // (7.x: and prestige), the map values, seven flags and the honor block
                packet.setOpcode(SMSG_PVP_LOG_DATA);

                int8_t teamCount[2] = { 0, 0 };
                for (const auto& p : input.players)
                {
                    if (p.bgTeam < 2 && teamCount[p.bgTeam] < 127)
                        ++teamCount[p.bgTeam];
                }

                const uint32_t statCount = input.fieldCount < 5 ? input.fieldCount : 5;

                packet.writeBit(false);                                 // ratings
                packet.writeBit(input.hasEnded);
                packet.flushBits();
                packet << static_cast<uint32_t>(input.players.size());
                packet << teamCount[0] << teamCount[1];
                if (input.hasEnded)
                    packet << input.winningTeam;

                for (const auto& p : input.players)
                {
                    packet << WoWGuid(p.guid).toGuid128(m_protocol.realmId, m_receiverMapId);
                    packet << p.killingBlows;
                    packet << p.damageDone;
                    packet << p.healingDone;
                    packet << statCount;
                    packet << int32_t(0);                               // specialisation
                    packet << uint32_t(0);
                    packet << uint32_t(0);                              // race
                    if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                        packet << uint32_t(0);                          // prestige

                    for (uint32_t x = 0; x < statCount; ++x)
                        packet << p.miscData[x];

                    packet.writeBit(p.bgTeam == hordeTeamId);
                    packet.writeBit(true);                              // in the battleground
                    packet.writeBit(!input.isArena);                    // honor block
                    packet.writeBit(false);
                    packet.writeBit(false);
                    packet.writeBit(false);
                    packet.writeBit(false);
                    packet.flushBits();

                    if (!input.isArena)
                    {
                        packet << p.honorableKills;
                        packet << p.deaths;
                        packet << p.bonusHonor;
                    }
                }
                return true;
            }

            if (m_protocol.isMop())
            {
                // Cata split the old merged MSG_PVP_LOG_DATA opcode into a dedicated client/server pair;
                // the wire shape changed at the same time.
                packet.setOpcode(SMSG_PVP_LOG_DATA);

                uint32_t allianceCount = 0;
                uint32_t hordeCount = 0;
                for (const auto& p : input.players)
                {
                    if (p.bgTeam == hordeTeamId)
                        ++hordeCount;
                    else
                        ++allianceCount;
                }

                packet << uint8_t(allianceCount);
                packet << uint8_t(hordeCount);

                packet.writeBit(input.hasEnded);
                packet.writeBit(0); // Unk - some player stuff
                packet.writeBit(0); // isRated - arena rating display is not sent on Mop

                packet.writeBits(input.players.size(), 19);

                ByteBuffer buff;
                for (const auto& p : input.players)
                {
                    const WoWGuid guid(p.guid);

                    packet.writeBit(guid[6]);
                    packet.writeBit(p.bgTeam == hordeTeamId ? 0 : 1);
                    packet.writeBit(0); // Rating Change
                    packet.writeBit(guid[0]);
                    packet.writeBit(0); // MMR Change
                    packet.writeBit(guid[7]);
                    packet.writeBit(0); // PreMatch MMR
                    packet.writeBit(guid[3]);
                    packet.writeBit(0); // Prematch Rating
                    packet.writeBit(guid[4]);
                    packet.writeBit(guid[1]);

                    buff << p.healingDone;
                    buff.writeByteSeq(guid[4]);
                    buff.writeByteSeq(guid[5]);
                    buff.writeByteSeq(guid[2]);

                    if (!input.isArena)
                    {
                        buff << p.deaths;
                        buff << p.honorableKills;
                        buff << uint32_t(p.bonusHonor / 100);
                    }

                    buff.writeByteSeq(guid[3]);
                    buff << p.damageDone;
                    buff << p.killingBlows;
                    buff.writeByteSeq(guid[1]);
                    buff.writeByteSeq(guid[6]);
                    buff.writeByteSeq(guid[7]);
                    buff.writeByteSeq(guid[0]);
                    buff << int32_t(0); // active talent spec - not modelled by AscEmu

                    packet.writeBits(input.fieldCount, 22);
                    for (uint32_t x = 0; x < input.fieldCount && x < 5; ++x)
                        buff << p.miscData[x];

                    packet.writeBit(1); // player is in world
                    packet.writeBit(!input.isArena);
                    packet.writeBit(guid[5]);
                    packet.writeBit(guid[2]);
                }

                packet.flushBits();
                packet.append(buff);

                if (input.hasEnded)
                    packet << uint8_t(input.winningTeam);

                return true;
            }
            else if (m_protocol.isCata())
            {
                packet.setOpcode(SMSG_PVP_LOG_DATA);

                packet.writeBit(input.rated);
                packet.writeBit(input.isArena);

                if (input.isArena)
                {
                    for (uint8_t i = 0; i < 2; ++i)
                        packet.writeBits(0, 8); // arena team name length - not modelled by AscEmu
                }

                const size_t countPos = packet.bitwpos();
                packet.writeBits(0, 21); // player count, patched below

                ByteBuffer buff;
                for (const auto& p : input.players)
                {
                    const WoWGuid guid(p.guid);

                    packet.writeBit(0); // Unk 1
                    packet.writeBit(0); // Unk 2
                    packet.writeBit(guid[2]);
                    packet.writeBit(input.isArena ? 0 : 1);
                    packet.writeBit(0); // Unk 4
                    packet.writeBit(0); // Unk 5
                    packet.writeBit(0); // Unk 6
                    packet.writeBit(guid[3]);
                    packet.writeBit(guid[0]);
                    packet.writeBit(guid[5]);
                    packet.writeBit(guid[1]);
                    packet.writeBit(guid[6]);
                    packet.writeBit(p.bgTeam);
                    packet.writeBit(guid[7]);

                    buff << p.healingDone;
                    buff << p.damageDone;

                    if (!input.isArena)
                    {
                        buff << uint32_t(p.bonusHonor / 100);
                        buff << p.deaths;
                        buff << p.honorableKills;
                    }

                    buff.writeByteSeq(guid[4]);
                    buff << p.killingBlows;
                    buff.writeByteSeq(guid[5]);
                    buff.writeByteSeq(guid[1]);
                    buff.writeByteSeq(guid[6]);
                    buff << int32_t(0); // primary talent tree - not modelled by AscEmu

                    if (input.isArena)
                    {
                        packet.writeBits(0, 24); // arena scores carry no objectives block
                    }
                    else
                    {
                        packet.writeBits(input.fieldCount, 24);
                        for (uint32_t x = 0; x < input.fieldCount && x < 5; ++x)
                            buff << p.miscData[x];
                    }

                    packet.writeBit(guid[4]);

                    buff.writeByteSeq(guid[0]);
                    buff.writeByteSeq(guid[3]);
                    buff.writeByteSeq(guid[7]);
                    buff.writeByteSeq(guid[2]);
                }

                packet.putBits(countPos, input.players.size(), 21);
                packet.writeBit(input.hasEnded);

                if (input.rated)
                {
                    for (uint8_t i = 0; i < 2; ++i)
                    {
                        packet << uint32_t(0); // matchmaker rating - not modelled by AscEmu
                        packet << uint32_t(0); // rating lost - not modelled by AscEmu
                        packet << uint32_t(0); // rating won - not modelled by AscEmu
                    }
                }

                packet.flushBits();
                packet.append(buff);

                if (input.isArena)
                {
                    for (uint8_t i = 0; i < 2; ++i)
                        packet.writeString(""); // arena team name - not modelled by AscEmu
                }

                uint32_t allianceCount = 0;
                uint32_t hordeCount = 0;
                for (const auto& p : input.players)
                {
                    if (p.bgTeam == hordeTeamId)
                        ++hordeCount;
                    else
                        ++allianceCount;
                }

                packet << uint8_t(hordeCount);

                if (input.hasEnded)
                    packet << uint8_t(input.winningTeam);

                packet << uint8_t(allianceCount);

                return true;
            }
            else if (m_protocol.expansion <= WoW::Expansion::_WotLK)
            {
                if (input.isArena)
                {
                    if (!input.hasEnded)
                        return true; // matches original: packet is still sent with no payload past the opcode

                    packet << uint8_t(1);

                    if (!input.rated)
                    {
                        packet << uint32_t(0); //uint32_t(negative rating)
                        packet << uint32_t(0); //uint32_t(positive rating)
                        packet << uint32_t(0); //uint32_t(0)[<-this is the new field in 3.1]
                        packet << uint8_t(0);  //name if available / which is a null-terminated string, and we send an uint8_t(0), so we provide a zero length name string
                        packet << uint32_t(0);
                        packet << uint32_t(0);
                        packet << uint32_t(0);
                        packet << uint8_t(0);
                    }
                    else
                    {
                        if (input.arenaTeamExists[0])
                        {
                            packet << uint32_t(0);
                            packet << uint32_t(3000 + input.deltaRating[0]);
                            packet << uint32_t(0);
                            packet << uint8_t(0);
                        }
                        else
                        {
                            packet << uint32_t(0);
                            packet << uint32_t(0);
                            packet << uint32_t(0);
                            packet << uint8_t(0);
                        }

                        if (input.arenaTeamExists[1])
                        {
                            packet << uint32_t(0);
                            packet << uint32_t(3000 + input.deltaRating[1]);
                            packet << uint32_t(0);
                            packet << uint8_t(0);
                        }
                        else
                        {
                            packet << uint32_t(0);
                            packet << uint32_t(0);
                            packet << uint32_t(0);
                            packet << uint8_t(0);
                        }
                    }

                    packet << uint8_t(1);
                    packet << uint8_t(input.winningTeam);

                    packet << uint32_t(input.players.size());

                    for (const auto& p : input.players)
                    {
                        packet << uint64_t(p.guid);
                        packet << p.killingBlows;
                        packet << uint8_t(p.bgTeam);
                        packet << p.damageDone;
                        packet << p.healingDone;
                        packet << uint32_t(0);
                    }
                }
                else
                {
                    // 1.x knows no arenas and has no byte for them
                    if (!m_protocol.isClassic())
                        packet << uint8_t(0);

                    if (input.hasEnded)
                    {
                        packet << uint8_t(1);
                        packet << uint8_t(input.winningTeam ? 0 : 1);
                    }
                    else
                    {
                        packet << uint8_t(0);      // If the game has ended - this will be 1
                    }

                    packet << uint32_t(input.players.size());

                    for (const auto& p : input.players)
                    {
                        packet << uint64_t(p.guid);

                        if (m_protocol.isClassic())
                            packet << p.pvpRank;

                        packet << p.killingBlows;
                        packet << p.honorableKills;
                        packet << p.deaths;
                        packet << p.bonusHonor;

                        if (!m_protocol.isClassic())
                        {
                            packet << p.damageDone;
                            packet << p.healingDone;
                        }

                        packet << input.fieldCount;
                        for (uint32_t x = 0; x < input.fieldCount; ++x)
                            packet << p.miscData[x];
                    }
                }

                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
