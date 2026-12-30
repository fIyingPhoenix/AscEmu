/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <array>
#include <cstdint>
#include <utility>
#include <vector>

namespace AscEmu::Packets
{
    static inline constexpr uint8_t MAX_ACTION_SLOT = 10;
    using SmsgPetSpellsVector = std::vector<uint32_t>;
    using SmsgPetActionsArray = std::array<uint32_t, MAX_ACTION_SLOT>;

    static inline constexpr uint32_t packPetActionButtonData(uint32_t spellId, uint8_t state)
    {
        return (static_cast<uint32_t>(state) << 24) | spellId;
    }

    class SmsgPetSpells : public ManagedPacket
    {
    public:
        uint64_t guid;
        uint16_t family;
        uint32_t expireDuration;
        uint8_t reactState; // 0x0 = passive, 0x1 = defensive, 0x2 = aggressive
        uint8_t petAction; // 0x0 = stay, 0x1 = follow, 0x2 = attack
        uint16_t flags; // flags: 0xFF = disabled pet bar (eg. when pet stunned)
        SmsgPetActionsArray actions;
        SmsgPetSpellsVector spells;
        uint8_t cooldowns;

        bool resetSpells = false;

        SmsgPetSpells() : SmsgPetSpells(0, 0, 0, 0, 0, 0, SmsgPetActionsArray(), SmsgPetSpellsVector())
        {
        }

        SmsgPetSpells(uint64_t guid, uint16_t family, uint32_t expireDuration, uint8_t reactState, uint8_t petAction,
            uint16_t flags, SmsgPetActionsArray&& actions, SmsgPetSpellsVector&& spells) :
            ManagedPacket(SMSG_PET_SPELLS, 0),
            guid(guid),
            family(family),
            expireDuration(expireDuration),
            reactState(reactState),
            petAction(petAction),
            flags(flags),
            actions(std::move(actions)),
            spells(std::move(spells)),
            cooldowns(0)
        {
        }

        // Used with guid 0 to remove spells
        SmsgPetSpells(uint64_t guid) :
            ManagedPacket(SMSG_PET_SPELLS, 0),
            guid(guid),
            family(0),
            expireDuration(0),
            reactState(0),
            petAction(0),
            flags(0),
            actions(SmsgPetActionsArray()),
            spells(SmsgPetSpellsVector()),
            cooldowns(0),
            resetSpells(true)
        {
        }

    protected:
size_t expectedSize() const override
        {
            if (resetSpells)
                return 8;

            const size_t familySize = m_protocol.expansion >= WoW::Expansion::_WotLK ? 2 : 0;
            return 8 + familySize + 4 + 1 + 1 + 2 + (4 * MAX_ACTION_SLOT) + 1 +
                (4 * spells.size()) + 1;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // 6.x and 7.x: pet, family, specialisation, time limit, mode and orders, the ten buttons, then the counts
                // of spells, cooldowns and charges and the spells. A bar is taken away with an empty guid and no content.
                packet << (resetSpells ? WoWGuid128() : WoWGuid(guid).toGuid128(m_protocol.realmId, m_receiverMapId));
                packet << family;
                packet << uint16_t(0);                                  // specialisation
                packet << expireDuration;
                if (m_protocol.isWoD())
                {
                    packet << static_cast<uint32_t>(reactState + (static_cast<uint32_t>(petAction) << 8) + (static_cast<uint32_t>(flags) << 16));
                }
                else if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
                {
                    // 11.x and later: mode and flags in one byte each
                    packet << static_cast<uint8_t>(petAction);
                    packet << uint8_t(0);
                    packet << reactState;
                }
                else
                {
                    packet << static_cast<uint16_t>(petAction);
                    packet << reactState;
                }

                for (const auto slot : actions)
                    packet << slot;

                // 12.x: the bar has eighteen buttons, the further ones stay empty
                if (m_protocol.isMidnight())
                {
                    constexpr size_t buttonsOfTheBar = 18;
                    for (size_t i = actions.size(); i < buttonsOfTheBar; ++i)
                        packet << uint32_t(0);
                }

                packet << static_cast<uint32_t>(spells.size());
                packet << uint32_t(0);                                  // cooldowns
                packet << uint32_t(0);                                  // charges
                for (const auto spell : spells)
                    packet << spell;

                return true;
            }

            if (resetSpells)
            {
                packet << guid;
                return true;
            }

            packet << guid;
            if (m_protocol.expansion >= WoW::Expansion::_WotLK)
            {
                packet << family;
            }
            packet << expireDuration << reactState << petAction << flags;
            // Action bar
            for (const auto slot : actions)
                packet << slot;

            // Spell book
            packet << uint8_t(spells.size());
            if (!spells.empty())
            {
                for (const auto spell : spells)
                    packet << spell;
            }

            // TODO: cooldowns
            packet << cooldowns;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
