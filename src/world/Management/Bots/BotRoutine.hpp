/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotCombat.hpp"

#include <cstdint>
#include <span>

// The order in which a bot uses its attacks, for every expansion, class and role of its own.
//
// A routine is a list of steps, the most important one first. A decision in a fight takes the
// first step whose conditions are met and whose spell is ready. A step names the first rank of
// a spell, the bot casts the highest rank it knows. A step whose spell the bot does not know
// (its level, its talents) is left out.
//
// The tables are in BotRoutineVanilla.cpp, BotRoutineTbc.cpp and so on. Heals, interrupts,
// taunts, buffs and what keeps a bot alive are not in them, see BotCombat.

namespace Bots
{
    /// One step. The conditions are added in the table one after the other and all have to be met.
    struct RoutineStep
    {
        uint32_t spellId = 0;
        uint32_t auraId = 0;            // aura the spell leaves when it is not its own id
        uint32_t procId = 0;            // aura the bot has to have
        uint32_t replacedBy = 0;        // left out when the bot knows this spell
        uint8_t procStacks = 1;
        uint8_t victimStacks = 0;       // kept on the victim with this many stacks, 0: not looked at
        uint8_t selfStacks = 0;         // kept on the bot
        uint8_t comboPoints = 0;
        uint8_t enemyCount = 0;
        uint8_t victimBelow = 101;      // percent of health
        uint8_t victimAbove = 0;
        uint8_t healthBelow = 101;      // percent of health of the bot
        uint8_t healthAbove = 0;
        uint8_t powerAbove = 0;         // percent of the power the bot shows
        uint8_t powerBelow = 101;
        uint8_t resourceAmount = 0;
        int8_t resourceType = 0;        // PowerType
        uint8_t totemSlot = 0;          // SummonSlot, the totem is not there
        bool anyCaster = false;         // the aura of somebody else on the victim counts too
        bool strongOnly = false;
        bool isOnSelf = false;

        /// the victim has the aura of the bot, with this many stacks
        [[nodiscard]] constexpr RoutineStep keep(uint8_t stacks = 1, uint32_t aura = 0) const
        {
            RoutineStep step = *this;
            step.victimStacks = stacks;
            step.auraId = aura;
            return step;
        }

        /// like keep, for what is on a victim only once whoever cast it
        [[nodiscard]] constexpr RoutineStep keepShared(uint8_t stacks = 1, uint32_t aura = 0) const
        {
            RoutineStep step = keep(stacks, aura);
            step.anyCaster = true;
            return step;
        }

        /// the bot has the aura itself
        [[nodiscard]] constexpr RoutineStep keepSelf(uint32_t aura = 0) const
        {
            RoutineStep step = *this;
            step.selfStacks = 1;
            step.auraId = aura;
            step.isOnSelf = true;
            return step;
        }

        /// cast on the victim, leaves an aura on the bot
        [[nodiscard]] constexpr RoutineStep gains(uint32_t aura) const
        {
            RoutineStep step = *this;
            step.selfStacks = 1;
            step.auraId = aura;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep proc(uint32_t aura, uint8_t stacks = 1) const
        {
            RoutineStep step = *this;
            step.procId = aura;
            step.procStacks = stacks;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep combo(uint8_t points) const
        {
            RoutineStep step = *this;
            step.comboPoints = points;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep enemies(uint8_t count) const
        {
            RoutineStep step = *this;
            step.enemyCount = count;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep below(uint8_t percent) const
        {
            RoutineStep step = *this;
            step.victimBelow = percent;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep above(uint8_t percent) const
        {
            RoutineStep step = *this;
            step.victimAbove = percent;
            return step;
        }

        /// the bot itself is hurt
        [[nodiscard]] constexpr RoutineStep hurt(uint8_t percent) const
        {
            RoutineStep step = *this;
            step.healthBelow = percent;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep healthy(uint8_t percent) const
        {
            RoutineStep step = *this;
            step.healthAbove = percent;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep power(uint8_t percent) const
        {
            RoutineStep step = *this;
            step.powerAbove = percent;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep lowPower(uint8_t percent) const
        {
            RoutineStep step = *this;
            step.powerBelow = percent;
            return step;
        }

        /// a second power: holy power, chi, shadow orbs
        [[nodiscard]] constexpr RoutineStep resource(int8_t type, uint8_t amount) const
        {
            RoutineStep step = *this;
            step.resourceType = type;
            step.resourceAmount = amount;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep totem(uint8_t slot) const
        {
            RoutineStep step = *this;
            step.totemSlot = slot;
            step.isOnSelf = true;
            return step;
        }

        /// elites, players and what has much more health than the bot
        [[nodiscard]] constexpr RoutineStep strong() const
        {
            RoutineStep step = *this;
            step.strongOnly = true;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep onSelf() const
        {
            RoutineStep step = *this;
            step.isOnSelf = true;
            return step;
        }

        [[nodiscard]] constexpr RoutineStep unlessKnown(uint32_t spell) const
        {
            RoutineStep step = *this;
            step.replacedBy = spell;
            return step;
        }
    };

    [[nodiscard]] constexpr RoutineStep use(uint32_t spellId)
    {
        RoutineStep step;
        step.spellId = spellId;
        return step;
    }

    struct Routine
    {
        uint8_t playerClass;
        CombatRole role;
        std::span<RoutineStep const> steps;
    };

    [[nodiscard]] std::span<Routine const> getVanillaRoutines();
    [[nodiscard]] std::span<Routine const> getTbcRoutines();
    [[nodiscard]] std::span<Routine const> getWotlkRoutines();
    [[nodiscard]] std::span<Routine const> getCataRoutines();
    [[nodiscard]] std::span<Routine const> getMopRoutines();
    [[nodiscard]] std::span<Routine const> getWodRoutines();
    [[nodiscard]] std::span<Routine const> getLegionRoutines();

    /// the routine of the expansion the server runs, empty when there is none
    [[nodiscard]] std::span<RoutineStep const> findRoutine(uint8_t playerClass, CombatRole role);
}
