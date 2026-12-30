/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ItemInstanceHelpers.h"
#include "ManagedPacket.h"
#include "Management/Guild/GuildMgr.hpp"
#include "Management/ItemInterface.h"
#include "Objects/Units/Players/Player.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace AscEmu::Packets
{
    class SmsgInspectResultsUpdate : public ManagedPacket
    {
    public:
        Player* inspectedPlayer {nullptr};
        std::vector<uint32_t> talentIds;                        // known talents of the active spec
        std::vector<uint16_t> glyphs;                           // one entry per glyph slot of the active spec
        uint32_t specializationId = 0;                          // chosen specialization of the active spec, 0 = none

        SmsgInspectResultsUpdate() : SmsgInspectResultsUpdate(nullptr, {}, {}, 0)
        {
        }

        SmsgInspectResultsUpdate(Player* inspectedPlayer, std::vector<uint32_t> talentIds, std::vector<uint16_t> glyphs, uint32_t specializationId) :
            ManagedPacket(SMSG_INSPECT_RESULTS_UPDATE, 1000),
            inspectedPlayer(inspectedPlayer),
            talentIds(std::move(talentIds)),
            glyphs(std::move(glyphs)),
            specializationId(specializationId)
        {
        }

    private:
        // 6.x and 7.x: the player, the counts, class, specialisation and gender, then the equipped items, glyphs,
        // talents and the guild; 7.x sends the items after the talents and has no glyph slots
        bool internalSerialiseGuid128(WorldPacket& packet)
        {
            if (inspectedPlayer == nullptr)
                return false;

            packet.setOpcode(SMSG_INSPECT_RESULT);

            const auto itemInterface = inspectedPlayer->getItemInterface();
            uint32_t itemCount = 0;
            for (uint32_t itemSlot = EQUIPMENT_SLOT_START; itemSlot < EQUIPMENT_SLOT_END; ++itemSlot)
            {
                if (itemInterface->GetInventoryItem(static_cast<uint16_t>(itemSlot)) != nullptr)
                    ++itemCount;
            }

            const bool isLegion = m_protocol.isLegion();
            const Guild* const guild = sGuildMgr.getGuildById(inspectedPlayer->getGuildId());

            const auto writeItems = [&]()
            {
                for (uint32_t itemSlot = EQUIPMENT_SLOT_START; itemSlot < EQUIPMENT_SLOT_END; ++itemSlot)
                {
                    const auto item = itemInterface->GetInventoryItem(static_cast<uint16_t>(itemSlot));
                    if (item == nullptr)
                        continue;

                    constexpr uint32_t maxEnchantments = 15;
                    uint32_t enchantmentCount = 0;
                    for (uint8_t enchantSlot = 0; enchantSlot < MAX_ENCHANTMENT_SLOT; ++enchantSlot)
                    {
                        if (item->getEnchantmentId(enchantSlot) != 0 && enchantmentCount < maxEnchantments)
                            ++enchantmentCount;
                    }

                    const auto writeEnchantments = [&]()
                    {
                        uint32_t written = 0;
                        for (uint8_t enchantSlot = 0; enchantSlot < MAX_ENCHANTMENT_SLOT && written < enchantmentCount; ++enchantSlot)
                        {
                            const uint32_t enchantmentId = item->getEnchantmentId(enchantSlot);
                            if (enchantmentId == 0)
                                continue;

                            packet << enchantmentId << enchantSlot;
                            ++written;
                        }
                    };

                    const uint32_t itemId = item->getItemProperties()->ItemId;
                    const auto randomProperties = static_cast<int32_t>(item->getRandomPropertiesId());
                    const auto propertySeed = static_cast<int32_t>(item->getPropertySeed());

                    packet << WoWGuid(item->getCreatorGuid()).toGuid128(m_protocol.realmId, m_receiverMapId);
                    if (isLegion)
                    {
                        packet << static_cast<uint8_t>(itemSlot);
                        writeItemInstance(packet, m_protocol, itemId, randomProperties, propertySeed);
                        packet.writeBit(true);                          // usable
                        packet.writeBits(enchantmentCount, 4);
                        packet.writeBits(0, 2);                         // gems
                        packet.flushBits();
                        writeEnchantments();
                    }
                    else
                    {
                        writeItemInstance(packet, m_protocol, itemId, randomProperties, propertySeed);
                        packet << static_cast<uint8_t>(itemSlot);
                        packet << enchantmentCount;
                        writeEnchantments();
                        packet.writeBit(true);                          // usable
                        packet.flushBits();
                    }
                }
            };

            packet << WoWGuid(inspectedPlayer->getGuid()).toGuid128(m_protocol.realmId, m_receiverMapId);
            packet << itemCount;
            packet << static_cast<uint32_t>(isLegion ? 0 : glyphs.size());
            packet << static_cast<uint32_t>(talentIds.size());
            if (isLegion)
                packet << uint32_t(0);                                  // honor talents
            packet << int32_t(inspectedPlayer->getClass());
            packet << int32_t(specializationId);
            packet << int32_t(inspectedPlayer->getGender());

            if (!isLegion)
            {
                writeItems();
                for (const auto glyph : glyphs)
                    packet << glyph;
            }

            for (const auto talentId : talentIds)
                packet << static_cast<uint16_t>(talentId);

            packet.writeBit(guild != nullptr);
            packet.flushBits();

            if (isLegion)
                writeItems();

            if (guild != nullptr)
            {
                packet << WoWGuid(guild->getGUID()).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << int32_t(guild->getMembersCount());
                packet << int32_t(0);                                   // achievement points of the guild
            }

            return true;
        }

        // 8.x and later: the player with name, looks and equipped items, the counts of glyphs, talents and honor
        // talents, item level and honor, the rated brackets and the guild. The server keeps no azerite, no honor
        // talents, no rated brackets and no traits: these parts are sent empty.
        bool internalSerialiseModelInfo(WorldPacket& packet)
        {
            if (inspectedPlayer == nullptr)
                return false;

            packet.setOpcode(SMSG_INSPECT_RESULT);

            const bool isBfA = m_protocol.isBfA();
            const bool hasTraits = m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight);
            const bool hasTalentGroups = m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin);
            const bool isMidnight = m_protocol.isMidnight();

            const auto itemInterface = inspectedPlayer->getItemInterface();
            uint32_t itemCount = 0;
            for (uint32_t itemSlot = EQUIPMENT_SLOT_START; itemSlot < EQUIPMENT_SLOT_END; ++itemSlot)
            {
                if (itemInterface->GetInventoryItem(static_cast<uint16_t>(itemSlot)) != nullptr)
                    ++itemCount;
            }

            const Guild* const guild = sGuildMgr.getGuildById(inspectedPlayer->getGuildId());

            // the name length takes 6 bits
            std::string name = inspectedPlayer->getName();
            if (name.length() > 63)
                name.resize(63);

            // 10.x and later keep the talents as traits, 7.x and later have no glyph slots
            const uint32_t talentCount = hasTraits ? 0 : static_cast<uint32_t>(talentIds.size());

            packet << WoWGuid(inspectedPlayer->getGuid()).toGuid128(m_protocol.realmId, m_receiverMapId);
            packet << int32_t(specializationId);
            if (!isMidnight)
                packet << itemCount;

            packet.writeBits(static_cast<uint32_t>(name.length()), 6);
            packet.flushBits();
            packet << uint8_t(inspectedPlayer->getGender());
            if (isBfA)
            {
                packet << uint8_t(inspectedPlayer->getSkinColor());
                packet << uint8_t(inspectedPlayer->getHairColor());
                packet << uint8_t(inspectedPlayer->getHairStyle());
                packet << uint8_t(inspectedPlayer->getFacialFeatures());
                packet << uint8_t(inspectedPlayer->getFace());
            }
            packet << uint8_t(inspectedPlayer->getRace());
            packet << uint8_t(inspectedPlayer->getClass());
            if (isBfA)
                packet << uint8_t(0) << uint8_t(0) << uint8_t(0);       // further looks
            else
                packet << uint32_t(0);                                  // chosen looks
            packet.writeString(name);

            if (isMidnight)
                packet << itemCount;

            for (uint32_t itemSlot = EQUIPMENT_SLOT_START; itemSlot < EQUIPMENT_SLOT_END; ++itemSlot)
            {
                const auto item = itemInterface->GetInventoryItem(static_cast<uint16_t>(itemSlot));
                if (item == nullptr)
                    continue;

                constexpr uint32_t maxEnchantments = 15;
                uint32_t enchantmentCount = 0;
                for (uint8_t enchantSlot = 0; enchantSlot < MAX_ENCHANTMENT_SLOT; ++enchantSlot)
                {
                    if (item->getEnchantmentId(enchantSlot) != 0 && enchantmentCount < maxEnchantments)
                        ++enchantmentCount;
                }

                const uint32_t itemId = item->getItemProperties()->ItemId;
                const auto randomProperties = static_cast<int32_t>(item->getRandomPropertiesId());
                const auto propertySeed = static_cast<int32_t>(item->getPropertySeed());

                // 12.x has the item before its slot
                packet << WoWGuid(item->getCreatorGuid()).toGuid128(m_protocol.realmId, m_receiverMapId);
                if (isMidnight)
                    writeItemInstance(packet, m_protocol, itemId, randomProperties, propertySeed);
                packet << static_cast<uint8_t>(itemSlot);
                packet << uint32_t(0);                                  // azerite powers
                packet << uint32_t(0);                                  // azerite essences
                if (!isMidnight)
                    writeItemInstance(packet, m_protocol, itemId, randomProperties, propertySeed);
                packet.writeBit(true);                                  // usable
                packet.writeBits(enchantmentCount, 4);
                packet.writeBits(0, 2);                                 // gems
                packet.flushBits();

                uint32_t written = 0;
                for (uint8_t enchantSlot = 0; enchantSlot < MAX_ENCHANTMENT_SLOT && written < enchantmentCount; ++enchantSlot)
                {
                    const uint32_t enchantmentId = item->getEnchantmentId(enchantSlot);
                    if (enchantmentId == 0)
                        continue;

                    packet << enchantmentId << enchantSlot;
                    ++written;
                }
            }

            // a talent group list without groups: unspent points, active group, count, pet flag
            const auto writeNoTalentGroups = [&]()
            {
                packet << int32_t(0);
                packet << uint8_t(0);
                packet << uint32_t(0);
                packet.writeBit(false);
                packet.flushBits();
            };

            // the rated brackets, all without games: 6 up to 9.x, 9 from 10.x; the number of values differs
            const auto writeBrackets = [&]()
            {
                const auto bracketCount = static_cast<uint8_t>(hasTraits ? 9 : 6);
                for (uint8_t bracket = 0; bracket < bracketCount; ++bracket)
                {
                    packet << bracket;
                    if (hasTalentGroups)
                    {
                        for (uint8_t i = 0; i < 12; ++i)
                            packet << int32_t(0);
                        packet << uint8_t(0);                           // best tier of the season
                        for (uint8_t i = 0; i < 4; ++i)
                            packet << int32_t(0);
                    }
                    else
                    {
                        const auto valueCount = static_cast<uint8_t>(hasTraits ? 17 : (isBfA ? 9 : 12));
                        for (uint8_t i = 0; i < valueCount; ++i)
                            packet << int32_t(0);
                    }
                    packet.writeBit(false);                             // disqualified
                    packet.flushBits();
                }
            };

            // level and specialisation, then a trait set without entries; 12.x adds a second empty list
            const auto writeNoTraits = [&]()
            {
                packet << int32_t(inspectedPlayer->getLevel());
                packet << int32_t(specializationId);
                packet << int32_t(0);                                   // id
                packet << int32_t(0);                                   // type
                packet << uint32_t(0);                                  // entries
                if (hasTalentGroups)
                    packet << uint32_t(0);                              // sub trees
                packet.writeBits(0, 9);                                 // name
                packet.flushBits();
                if (isMidnight)
                    packet << uint32_t(0);
            };

            packet << uint32_t(0);                                      // glyphs
            packet << talentCount;
            packet << uint32_t(0);                                      // honor talents
            if (isMidnight)
            {
                writeNoTalentGroups();
                packet << int32_t(0);                                   // item level
                writeBrackets();
            }
            else
            {
                packet << int32_t(0);                                   // item level
            }
            packet << uint8_t(0);                                       // highest rank
            packet << static_cast<uint16_t>(std::min<uint32_t>(inspectedPlayer->getKillsToday(), 0xFFFF));
            packet << static_cast<uint16_t>(std::min<uint32_t>(inspectedPlayer->getKillsYesterday(), 0xFFFF));
            packet << uint32_t(inspectedPlayer->getKillsLifetime());
            packet << uint32_t(0);                                      // honor level
            if (isMidnight)
            {
                packet << uint32_t(0);                                  // honor of this level
                packet << uint32_t(0);                                  // honor to the next level
                writeNoTraits();
            }

            if (!hasTraits)
            {
                for (const auto talentId : talentIds)
                    packet << static_cast<uint16_t>(talentId);
            }

            if (hasTalentGroups && !isMidnight)
                writeNoTalentGroups();

            packet.writeBit(guild != nullptr);
            packet.writeBit(false);                                     // azerite level
            packet.flushBits();

            if (!isMidnight)
                writeBrackets();

            if (guild != nullptr)
            {
                packet << WoWGuid(guild->getGUID()).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << int32_t(guild->getMembersCount());
                packet << int32_t(0);                                   // achievement points of the guild
            }

            if (hasTraits && !isMidnight)
                writeNoTraits();

            return true;
        }

    protected:
        size_t expectedSize() const override
        {
            if (inspectedPlayer == nullptr)
                return 0;

            return 8 + 8                                                           // player guid, guild guid
                + (EQUIPMENT_SLOT_END - EQUIPMENT_SLOT_START) * 32                // per-slot item/enchant block
                + 32                                                               // glyphs
                + 4 + 512;                                                        // talent points + talent block
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
                return internalSerialiseGuid128(packet);

            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_BfA))
                return internalSerialiseModelInfo(packet);

            if (inspectedPlayer == nullptr)
                return false;

            // replaces SMSG_INSPECT_TALENT since Mop
            if (m_protocol.isMop())
            {
                uint32_t slotCount = 0;
                uint32_t glyphCount = 0;
                uint32_t talentCount = 0;

                WoWGuid guid = inspectedPlayer->getGuid();
                Guild* guild = sGuildMgr.getGuildById(inspectedPlayer->getGuildId());
                WoWGuid guildGuid = guild ? guild->getGUID() : 0;

                ByteBuffer enchantData;

                packet.writeBit(guild ? 1 : 0);
                packet.writeBit(guid[2]);

                if (guild)
                {
                    packet.writeBit(guildGuid[7]);
                    packet.writeBit(guildGuid[0]);
                    packet.writeBit(guildGuid[5]);
                    packet.writeBit(guildGuid[3]);
                    packet.writeBit(guildGuid[2]);
                    packet.writeBit(guildGuid[4]);
                    packet.writeBit(guildGuid[6]);
                    packet.writeBit(guildGuid[1]);
                }

                packet.writeBit(guid[4]);
                packet.writeBit(guid[3]);
                packet.writeBit(guid[5]);
                packet.writeBit(guid[7]);

                size_t slotCountBitPos = packet.bitwpos();
                packet.writeBits(0, 20);

                packet.writeBit(guid[0]);

                auto itemInterface = inspectedPlayer->getItemInterface();
                for (uint32_t itemSlot = EQUIPMENT_SLOT_START; itemSlot < EQUIPMENT_SLOT_END; ++itemSlot)
                {
                    const auto inventoryItem = itemInterface->GetInventoryItem(static_cast<uint16_t>(itemSlot));
                    if (!inventoryItem)
                        continue;

                    ++slotCount;

                    WoWGuid creatorGuid = inventoryItem->getCreatorGuid();
                    uint32_t enchantCount = 0;

                    packet.writeBit(creatorGuid[1]);
                    packet.writeBit(0); // unk1
                    packet.writeBit(0);
                    packet.writeBit(creatorGuid[3]);

                    size_t enchCountBitPos = packet.bitwpos();
                    packet.writeBits(0, 21);

                    packet.writeBit(creatorGuid[2]);
                    packet.writeBit(creatorGuid[6]);
                    packet.writeBit(creatorGuid[4]);

                    packet.writeBit(0); // unk2

                    packet.writeBit(creatorGuid[0]);
                    packet.writeBit(creatorGuid[5]);
                    packet.writeBit(creatorGuid[7]);

                    enchantData.writeByteSeq(creatorGuid[3]);
                    enchantData << uint32_t(0);

                    for (uint8_t enchantSlot = 0; enchantSlot < MAX_ENCHANTMENT_SLOT; ++enchantSlot)
                    {
                        uint32_t enchantId = inventoryItem->getEnchantmentId(enchantSlot);

                        if (!enchantId)
                            continue;

                        ++enchantCount;
                        enchantData << enchantId;
                        enchantData << uint8_t(enchantSlot);
                    }

                    packet.putBits(enchCountBitPos, enchantCount, 21);

                    enchantData << inventoryItem->getEntry();

                    enchantData.writeByteSeq(creatorGuid[6]);
                    enchantData.writeByteSeq(creatorGuid[4]);
                    enchantData.writeByteSeq(creatorGuid[7]);
                    enchantData.writeByteSeq(creatorGuid[2]);

                    enchantData.writeByteSeq(creatorGuid[5]);

                    enchantData << uint8_t(itemSlot);

                    enchantData.writeByteSeq(creatorGuid[0]);
                    enchantData.writeByteSeq(creatorGuid[1]);
                }

                packet.putBits(slotCountBitPos, slotCount, 20);

                size_t glyphCountBitPos = packet.bitwpos();
                packet.writeBits(0, 23);

                size_t talentCountBitPos = packet.bitwpos();
                packet.writeBits(0, 23);

                packet.writeBit(guid[6]);
                packet.writeBit(guid[1]);
                packet.flushBits();

                packet.writeByteSeq(guid[1]);
                packet.writeByteSeq(guid[4]);
                packet.writeByteSeq(guid[2]);

                packet.append(enchantData);

                if (guild)
                {
                    packet.writeByteSeq(guildGuid[6]);
                    packet.writeByteSeq(guildGuid[2]);
                    packet.writeByteSeq(guildGuid[5]);
                    packet.writeByteSeq(guildGuid[0]);

                    packet << uint32_t(guild->getMembersCount());

                    packet.writeByteSeq(guildGuid[4]);
                    packet.writeByteSeq(guildGuid[7]);

                    packet << uint64_t(guild->getExperience());

                    packet.writeByteSeq(guildGuid[1]);

                    packet << uint32_t(guild->getLevel());

                    packet.writeByteSeq(guildGuid[3]);
                }

                packet.writeByteSeq(guid[5]);

                for (const auto glyph : glyphs)
                {
                    if (glyph)
                    {
                        ++glyphCount;
                        packet << glyph;
                    }
                }

                packet.putBits(glyphCountBitPos, glyphCount, 23);

                packet.writeByteSeq(guid[0]);

                packet << uint32_t(specializationId);

                for (const auto talentId : talentIds)
                {
                    packet << uint16_t(talentId);
                    ++talentCount;
                }

                packet.putBits(talentCountBitPos, talentCount, 23);

                packet.writeByteSeq(guid[7]);
                packet.writeByteSeq(guid[3]);
                packet.writeByteSeq(guid[6]);

                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
