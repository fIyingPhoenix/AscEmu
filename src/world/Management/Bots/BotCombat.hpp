/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

class Player;
class Unit;
class SpellInfo;

//////////////////////////////////////////////////////////////////////////////////////////
// Class play of the test bots
//
// A bot fights with the spells of its class the way a player does: it heals, interrupts,
// taunts, keeps its buffs up, uses its cooldowns and its damage over time spells. Nothing
// here names a spell: every spell the bot knows is sorted into a category by what its
// record says it does (effects, aura names, targets, cooldown, rank chain), once per level.
// The order of its attacks comes from the routine of its expansion, class and role, see
// BotRoutine.hpp. Without one (too few of its spells are known) the sorted spells are used.
//
// Everything runs on the map thread of the bot and touches the bot, its victim and the
// members of its party that are on the same map.

namespace Bots
{
    struct BotState;
    struct RoutineStep;

    /// what a bot does in a fight
    enum class CombatRole : uint8_t
    {
        Damage,
        Tank,
        Healer
    };

    enum class SpellCategory : uint8_t
    {
        Heal,               // direct heal on one target
        HealOverTime,
        GroupHeal,
        Damage,             // direct damage on one target
        DamageOverTime,
        AreaDamage,
        Debuff,             // negative aura without damage
        Control,            // stun or silence, something damage does not break
        Interrupt,
        Taunt,
        Threat,
        SelfBuff,
        GroupBuff,          // a buff that can be given to somebody else
        Stance,             // stance or form
        Defensive,          // absorb, immunity or less damage taken, on the bot itself
        Offensive,          // more damage or haste on the bot itself, long cooldown
        Dispel,
        Resurrect,
        PetSummon,
        Count
    };

    /// one spell of the book, with what is asked about it in every decision
    struct BookSpell
    {
        SpellInfo const* spell = nullptr;
        float range = 0.0f;                 // 0: no range to check
        uint32_t castTime = 0;              // ms
        int32_t value = 0;                  // heals: the base amount, stances: the form
        uint32_t retryAt = 0;               // ms time from which it may be tried again
        uint32_t castAt = 0;                // ms time of the last cast that worked
        uint8_t fails = 0;                  // casts in a row that the core refused
        bool castOnce = false;              // castAt is set
        bool atDestination = false;         // is put on the ground
        bool aroundCaster = false;          // area spell that hits around or in front of the bot
        bool partyWide = false;             // one cast is for the whole party
        bool selfOnly = false;              // cannot be cast on somebody else
        bool needsComboPoints = false;
        bool tankOnly = false;              // a buff that raises threat
        bool skip = false;                  // another buff of the bot pushes this one out
    };

    /// one step of the routine with the rank of its spell the bot casts
    struct RoutineSpell
    {
        RoutineStep const* step = nullptr;
        BookSpell entry;
    };

    struct SpellBook
    {
        uint32_t level = 0;                 // level the book was made for, 0: not made
        CombatRole routineRole = CombatRole::Damage;
        uint32_t routineCastAt = 0;         // ms time of the last cast of the routine
        std::vector<RoutineSpell> routine;  // empty: the sorted spells are used
        std::array<std::vector<BookSpell>, static_cast<size_t>(SpellCategory::Count)> spells;

        [[nodiscard]] std::vector<BookSpell>& of(SpellCategory category) { return spells[static_cast<size_t>(category)]; }
        [[nodiscard]] std::vector<BookSpell> const& of(SpellCategory category) const { return spells[static_cast<size_t>(category)]; }
        [[nodiscard]] bool has(SpellCategory category) const { return !of(category).empty(); }
    };

    [[nodiscard]] bool canTank(uint8_t playerClass);
    [[nodiscard]] bool canHeal(uint8_t playerClass);

    /// sorts the spells the bot knows into the book, call when the level or the spells changed
    void buildSpellBook(Player& bot, SpellBook& book);

    /// one decision in a fight, true when a spell was cast
    bool castInFight(Player& bot, BotState& state, Unit& victim);

    enum class UpkeepResult : uint8_t
    {
        Nothing,
        Waiting,            // stopped to cast at the next decision
        Cast
    };

    /// one decision outside of a fight: stance, buffs, pet, heals, resurrection
    UpkeepResult castUpkeep(Player& bot, BotState& state);

    /// A healer looks at its party and heals who needs it: in a fight and outside of one, with
    /// or without a victim of its own. Cast: a heal was cast. Waiting: the bot stopped walking
    /// for a heal that comes with the next decision.
    UpkeepResult castGroupHeal(Player& bot, BotState& state);

    /// the bot has spells that make it stay away from its victim
    [[nodiscard]] bool hasRangedAttack(SpellBook const& book);

    /// a boss of a dungeon or of the world
    [[nodiscard]] bool isBoss(Unit& unit);

    /// a member of the party next to the dead bot can bring it back
    [[nodiscard]] bool hasResurrectorNear(Player& bot, BotState const& state);
}
