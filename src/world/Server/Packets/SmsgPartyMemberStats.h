/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PartyMemberStatsClassic.hpp"
#include "Management/Group.h"
#include "Objects/Units/Creatures/Pet.h"
#include "Objects/Units/Players/Player.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Spell/SpellAura.hpp"

#include <cstdint>
#include <string>
#include <utility>

namespace AscEmu::Packets
{
    class SmsgPartyMemberStats : public ManagedPacket
    {
    public:
        WoWGuid memberGuid;
        uint32_t mask {0};
        Player* playerMember {nullptr};

        SmsgPartyMemberStats(WoWGuid memberGuid, uint32_t mask) :
            ManagedPacket(SMSG_PARTY_MEMBER_STATS, 0),
            memberGuid(memberGuid),
            mask(mask)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        /// The flags of the aura as 5.x and later clients read them.
        static uint8_t modernAuraFlags(Aura const* aura)
        {
            const uint8_t auraFlags = aura->getAuraFlags();

            uint8_t flags = 0;
            if (auraFlags & AFLAG_IS_CASTER)
                flags |= 0x01;
            flags |= static_cast<uint8_t>((auraFlags & AFLAG_NEGATIVE) ? 0x10 : 0x02);
            if (auraFlags & AFLAG_DURATION)
                flags |= 0x04;
            return flags;
        }

        /// Writes the visible auras of the unit, each with its flags, its effects and no effect values.
        /// Returns their number, the caller places it.
        static uint32_t writeAuras(WorldPacket& packet, Unit const* unit, bool wideFlags = false)
        {
            uint32_t count = 0;
            for (uint8_t slot = 0; slot < 64; ++slot)
            {
                const auto aura = unit->getAuraWithVisualSlot(slot);
                if (aura == nullptr)
                    continue;

                packet << uint32_t(aura->getSpellId());
                if (wideFlags)
                    packet << uint16_t(modernAuraFlags(aura));
                else
                    packet << modernAuraFlags(aura);
                packet << uint32_t(aura->getAuraFlags() & (AFLAG_EFFECT_1 | AFLAG_EFFECT_2 | AFLAG_EFFECT_3));
                packet << uint32_t(0);
                ++count;
            }
            return count;
        }

        /// 6.x and 7.x always list the whole state of the member.
        bool internalSerialiseGuid128(WorldPacket& packet, Player* player) const
        {
            // 7.x and later: the guid after the state (12.x before it again) and a wider model of the pet.
            // 9.x and later: wider aura flags, the timewalking options and an empty dungeon score. 11.x and later: a wider status
            const bool isLegion = m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion);
            const bool fromShadowlands = m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands);
            const bool fromWarWithin = m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin);
            const bool guidFirst = !isLegion || m_protocol.isMidnight();
            const bool hidden = player->m_isGmInvisible;
            const auto memberGuid128 = memberGuid.toGuid128(m_protocol.realmId, m_receiverMapId);
            const auto powerType = player->getPowerType();

            // not sent for an enemy
            packet.writeBit(false);
            packet.flushBits();

            if (guidFirst)
                packet << memberGuid128;

            // the member is of the home party
            packet << uint8_t(1) << uint8_t(0);
            if (fromWarWithin)
                packet << uint32_t(hidden ? uint32_t(MEMBER_STATUS_OFFLINE) : player->getGroupStatus());
            else
                packet << uint16_t(hidden ? uint16_t(MEMBER_STATUS_OFFLINE) : player->getGroupStatus());
            packet << uint8_t(powerType);
            packet << uint16_t(0);                  // display of an alternative power
            packet << uint32_t(player->getHealth());
            packet << uint32_t(player->getMaxHealth());
            packet << uint16_t(player->getPower(powerType));
            packet << uint16_t(player->getMaxPower(powerType));
            packet << uint16_t(player->getLevel());
            packet << uint16_t(0);                  // specialization
            packet << uint16_t(player->getZoneId());
            packet << uint16_t(0);                  // building group
            packet << uint32_t(0);                  // building doodad
            packet << int16_t(player->GetPositionX());
            packet << int16_t(player->GetPositionY());
            packet << int16_t(player->GetPositionZ());
            packet << uint32_t(player->getVehicleSeatId());

            // the aura count comes before the phases, the auras after them
            const auto countPos = packet.wpos();
            packet << uint32_t(0);

            // not phased, no personal phase, no listed phase
            packet << uint32_t(0x08) << uint32_t(0) << WoWGuid128();

            const auto writeDungeonScore = [&packet]()
            {
                // both scores and no listed run
                packet << float(0.0f) << float(0.0f) << uint32_t(0);
            };

            // timewalking: no condition and every expansion open. 11.x and later name the faction groups of the member
            // between the two: the group of all players and the group of the side
            if (fromWarWithin)
            {
                constexpr int8_t playerGroup = 0x01;
                constexpr int8_t allianceGroup = 0x02;
                constexpr int8_t hordeGroup = 0x04;
                packet << uint32_t(0) << static_cast<int8_t>(playerGroup | (player->isTeamHorde() ? hordeGroup : allianceGroup)) << uint32_t(0);
            }
            else if (fromShadowlands)
                packet << uint32_t(0) << int32_t(0) << uint32_t(0);

            if (m_protocol.isMidnight())
                writeDungeonScore();

            packet.put<uint32_t>(countPos, hidden ? 0 : writeAuras(packet, player, fromShadowlands));

            const Pet* pet = hidden ? nullptr : player->getPet();
            packet.writeBit(pet != nullptr);
            packet.flushBits();

            if (fromShadowlands && !m_protocol.isMidnight())
                writeDungeonScore();

            if (pet != nullptr)
            {
                packet << WoWGuid(pet->getGuid()).toGuid128(m_protocol.realmId, m_receiverMapId);
                if (isLegion)
                    packet << uint32_t(pet->getDisplayId());
                else
                    packet << uint16_t(pet->getDisplayId());
                packet << uint32_t(pet->getHealth());
                packet << uint32_t(pet->getMaxHealth());

                const auto petCountPos = packet.wpos();
                packet << uint32_t(0);
                packet.put<uint32_t>(petCountPos, writeAuras(packet, pet, fromShadowlands));

                const std::string petName = pet->getName().substr(0, 255);
                packet.writeBits(petName.size(), 8);
                packet.flushBits();
                packet.writeString(petName);
            }

            if (!guidFirst)
                packet << memberGuid128;

            return true;
        }

        /// 5.x has own flag values and lists a height with the position; auras and phases are not listed.
        bool internalSerialiseMop(WorldPacket& packet, Player* player) const
        {
            enum : uint32_t
            {
                flagStatus = 0x00000001, flagCurHp = 0x00000004, flagMaxHp = 0x00000008, flagPowerType = 0x00000010,
                flagCurPower = 0x00000040, flagMaxPower = 0x00000080, flagLevel = 0x00000100, flagZone = 0x00000200,
                flagPosition = 0x00000800, flagPetGuid = 0x00002000, flagPetName = 0x00004000,
                flagPetModel = 0x00008000, flagPetCurHp = 0x00010000, flagPetMaxHp = 0x00020000,
                flagPetPowerType = 0x00040000, flagPetCurPower = 0x00100000, flagPetMaxPower = 0x00200000,
                flagVehicleSeat = 0x00800000
            };

            static constexpr std::pair<uint32_t, uint32_t> flagMap[] =
            {
                { GROUP_UPDATE_FLAG_STATUS, flagStatus }, { GROUP_UPDATE_FLAG_CUR_HP, flagCurHp },
                { GROUP_UPDATE_FLAG_MAX_HP, flagMaxHp }, { GROUP_UPDATE_FLAG_POWER_TYPE, flagPowerType },
                { GROUP_UPDATE_FLAG_CUR_POWER, flagCurPower }, { GROUP_UPDATE_FLAG_MAX_POWER, flagMaxPower },
                { GROUP_UPDATE_FLAG_LEVEL, flagLevel }, { GROUP_UPDATE_FLAG_ZONE, flagZone },
                { GROUP_UPDATE_FLAG_POSITION, flagPosition }, { GROUP_UPDATE_FLAG_PET_GUID, flagPetGuid },
                { GROUP_UPDATE_FLAG_PET_NAME, flagPetName }, { GROUP_UPDATE_FLAG_PET_MODEL_ID, flagPetModel },
                { GROUP_UPDATE_FLAG_PET_CUR_HP, flagPetCurHp }, { GROUP_UPDATE_FLAG_PET_MAX_HP, flagPetMaxHp },
                { GROUP_UPDATE_FLAG_PET_POWER_TYPE, flagPetPowerType }, { GROUP_UPDATE_FLAG_PET_CUR_POWER, flagPetCurPower },
                { GROUP_UPDATE_FLAG_PET_MAX_POWER, flagPetMaxPower }, { GROUP_UPDATE_FLAG_VEHICLE_SEAT, flagVehicleSeat }
            };

            uint32_t clientMask = 0;
            for (const auto& [serverFlag, clientFlag] : flagMap)
                if (mask & serverFlag)
                    clientMask |= clientFlag;

            packet.writeBit(memberGuid[0]);
            packet.writeBit(memberGuid[5]);
            packet.writeBit(0);                 // not for an enemy
            packet.writeBit(memberGuid[1]);
            packet.writeBit(memberGuid[4]);
            packet.writeBit(1);                 // the listed values are complete
            packet.writeBit(memberGuid[6]);
            packet.writeBit(memberGuid[2]);
            packet.writeBit(memberGuid[7]);
            packet.writeBit(memberGuid[3]);
            packet.flushBits();

            packet.writeByteSeq(memberGuid[3]);
            packet.writeByteSeq(memberGuid[2]);
            packet.writeByteSeq(memberGuid[6]);
            packet.writeByteSeq(memberGuid[7]);
            packet.writeByteSeq(memberGuid[5]);
            packet << clientMask;
            packet.writeByteSeq(memberGuid[1]);
            packet.writeByteSeq(memberGuid[4]);
            packet.writeByteSeq(memberGuid[0]);

            ByteBuffer buffer;
            const auto powerType = player->getPowerType();

            if (clientMask & flagStatus)
                buffer << uint16_t(player->m_isGmInvisible ? uint16_t(MEMBER_STATUS_OFFLINE) : player->getGroupStatus());
            if (clientMask & flagCurHp)
                buffer << uint32_t(player->getHealth());
            if (clientMask & flagMaxHp)
                buffer << uint32_t(player->getMaxHealth());
            if (clientMask & flagPowerType)
                buffer << uint8_t(powerType);
            if (clientMask & flagCurPower)
                buffer << uint16_t(player->getPower(powerType));
            if (clientMask & flagMaxPower)
                buffer << uint16_t(player->getMaxPower(powerType));
            if (clientMask & flagLevel)
                buffer << uint16_t(player->getLevel());
            if (clientMask & flagZone)
                buffer << uint16_t(player->getZoneId());
            if (clientMask & flagPosition)
            {
                buffer << uint16_t(player->GetPositionX());
                buffer << uint16_t(player->GetPositionY());
                buffer << uint16_t(player->GetPositionZ());
            }

            const Pet* pet = player->getPet();
            if (clientMask & flagPetGuid)
                buffer << uint64_t(pet ? pet->getGuid() : 0);
            if (clientMask & flagPetName)
            {
                if (pet)
                    buffer << pet->getName().c_str();
                else
                    buffer << uint8_t(0);
            }
            if (clientMask & flagPetModel)
                buffer << uint16_t(pet ? pet->getDisplayId() : 0);
            if (clientMask & flagPetCurHp)
                buffer << uint32_t(pet ? pet->getHealth() : 0);
            if (clientMask & flagPetMaxHp)
                buffer << uint32_t(pet ? pet->getMaxHealth() : 0);
            if (clientMask & flagPetPowerType)
                buffer << uint8_t(pet ? pet->getPowerType() : 0);
            if (clientMask & flagPetCurPower)
                buffer << uint16_t(pet ? pet->getPower(pet->getPowerType()) : 0);
            if (clientMask & flagPetMaxPower)
                buffer << uint16_t(pet ? pet->getMaxPower(pet->getPowerType()) : 0);
            if (clientMask & flagVehicleSeat)
                buffer << uint32_t(player->getVehicleSeatId());

            packet << uint32_t(buffer.size());
            packet.append(buffer);
            return true;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            Player* player = playerMember;
            if (player == nullptr)
                return false;

            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return internalSerialiseGuid128(packet, player);

            if (m_protocol.isMop())
                return internalSerialiseMop(packet, player);

            // older clients

            if (m_protocol.isClassic())
            {
                packet << memberGuid;
                PartyMemberStatsClassic::write(packet, player, PartyMemberStatsClassic::toClassicMask(mask));
                return true;
            }

            if (m_protocol.isMop())
            {
                packet.writeBit(memberGuid[0]);
                packet.writeBit(memberGuid[5]);

                packet.writeBit(0);                 // unk

                packet.writeBit(memberGuid[1]);
                packet.writeBit(memberGuid[4]);

                packet.writeBit(1);                 // unk2 full update?

                packet.writeBit(memberGuid[6]);
                packet.writeBit(memberGuid[2]);
                packet.writeBit(memberGuid[7]);
                packet.writeBit(memberGuid[3]);

                packet.flushBits();

                packet.writeByteSeq(memberGuid[3]);
                packet.writeByteSeq(memberGuid[2]);
                packet.writeByteSeq(memberGuid[6]);
                packet.writeByteSeq(memberGuid[7]);
                packet.writeByteSeq(memberGuid[5]);

                packet << mask;

                packet.writeByteSeq(memberGuid[1]);
                packet.writeByteSeq(memberGuid[4]);
                packet.writeByteSeq(memberGuid[0]);
            }
            else
            {
                packet << memberGuid;
                packet << mask;
            }

            ByteBuffer buffer;

            if (mask & GROUP_UPDATE_FLAG_STATUS)
            {
                if (!player->m_isGmInvisible)
                    buffer << uint16_t(player->getGroupStatus());
                else
                    buffer << uint16_t(MEMBER_STATUS_OFFLINE);
            }

            if (mask & GROUP_UPDATE_FLAG_CUR_HP)
                buffer << uint32_t(player->getHealth());

            if (mask & GROUP_UPDATE_FLAG_MAX_HP)
                buffer << uint32_t(player->getMaxHealth());

            auto powerType = player->getPowerType();
            if (mask & GROUP_UPDATE_FLAG_POWER_TYPE)
                buffer << uint8_t(powerType);

            if (mask & GROUP_UPDATE_FLAG_CUR_POWER)
                buffer << uint16_t(player->getPower(powerType));

            if (mask & GROUP_UPDATE_FLAG_MAX_POWER)
                buffer << uint16_t(player->getMaxPower(powerType));

            if (mask & GROUP_UPDATE_FLAG_LEVEL)
                buffer << uint16_t(player->getLevel());

            if (mask & GROUP_UPDATE_FLAG_ZONE)
                buffer << uint16_t(player->getZoneId());

            if (mask & GROUP_UPDATE_FLAG_POSITION)
            {
                buffer << uint16_t(player->GetPositionX());
                buffer << uint16_t(player->GetPositionY());
            }

            if (!m_protocol.isMop())
            {
                if (mask & GROUP_UPDATE_FLAG_AURAS)
                {
                    uint64_t auramask = player->getAuraUpdateMaskForRaid();
                    buffer << uint64_t(auramask);
                    for (uint8_t i = 0; i < 64; ++i)
                    {
                        if (auramask & (uint64_t(1) << i))
                        {
                            Aura* aurApp = player->getAuraWithVisualSlot(i);
                            buffer << uint32_t(aurApp ? aurApp->getSpellId() : 0);
                            buffer << uint8_t(1);
                        }
                    }
                }
            }

            Pet* pet = player->getPet();
            if (mask & GROUP_UPDATE_FLAG_PET_GUID)
                buffer << uint64_t(pet ? pet->getGuid() : 0);

            if (mask & GROUP_UPDATE_FLAG_PET_NAME)
            {
                if (pet)
                    buffer << pet->getName().c_str();
                else
                    buffer << uint8_t(0);
            }

            if (mask & GROUP_UPDATE_FLAG_PET_MODEL_ID)
                buffer << uint16_t(pet ? pet->getDisplayId() : 0);


            if (mask & GROUP_UPDATE_FLAG_PET_CUR_HP)
                buffer << uint32_t(pet ? pet->getHealth() : 0);


            if (mask & GROUP_UPDATE_FLAG_PET_MAX_HP)
                buffer << uint32_t(pet ? pet->getMaxHealth() : 0);


            if (mask & GROUP_UPDATE_FLAG_PET_POWER_TYPE)
                buffer << uint8_t(pet ? pet->getPowerType() : 0);

            if (mask & GROUP_UPDATE_FLAG_PET_CUR_POWER)
                buffer << uint16_t(pet ? pet->getPower(pet->getPowerType()) : 0);


            if (mask & GROUP_UPDATE_FLAG_PET_MAX_POWER)
                buffer << uint16_t(pet ? pet->getMaxPower(pet->getPowerType()) : 0);


            if (mask & GROUP_UPDATE_FLAG_VEHICLE_SEAT)
                buffer << uint32_t(player->getVehicleSeatId());

            if (!m_protocol.isMop())
            {
                if (mask & GROUP_UPDATE_FLAG_PET_AURAS)
                {
                    if (pet)
                    {
                        uint64_t auramask = pet->getAuraUpdateMaskForRaid();
                        buffer << uint64_t(auramask);
                        for (uint8_t i = 0; i < 64; ++i)
                        {
                            if (auramask & (uint64_t(1) << i))
                            {
                                Aura* aurApp = pet->getAuraWithVisualSlot(i);
                                buffer << uint32_t(aurApp ? aurApp->getSpellId() : 0);
                                buffer << uint8_t(1);
                            }
                        }
                    }
                    else
                    {
                        buffer << uint64_t(0);
                    }
                }
            }

            if (m_protocol.isMop())
                packet << uint32_t(buffer.size());

            packet.append(buffer);

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
