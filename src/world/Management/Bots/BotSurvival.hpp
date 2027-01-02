/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Item;
class Player;
class SpellInfo;
class Unit;

//////////////////////////////////////////////////////////////////////////////////////////
// How the bots stay alive
//
// What a player does in a fight besides the spells of its class: it drinks a potion or uses
// a healthstone, it uses its trinkets and the abilities of its race, it breaks out of a stun
// or a fear, it uses the scrolls and elixirs it has found, and it runs when it is alone and
// the fight is lost.
//
// What an item or an ability is good for is read from its spell once, no list of items or
// spells is kept in the code. An item is used the way the core uses it for a client: the core
// takes it from the bag and keeps its cooldown.
//
// Only the bot itself is touched, on the thread that updates it. The table of the items is
// built once and only read afterwards, the counters are atomic.

namespace Bots
{
    struct BotState;

    /// what something a bot can use in a fight is good for
    enum class SurvivalUse : uint8_t
    {
        None,
        Health,         ///< gives health at once or over a few seconds
        Mana,           ///< gives mana at once
        BreakControl,   ///< ends a stun, a fear, a root
        Defense,        ///< less damage for a few seconds
        Offense,        ///< more damage for a few seconds
        Buff,           ///< a scroll, an elixir, a flask: a minute or longer
        StunAround,     ///< stuns who stands around the bot
        Interrupt,      ///< silences or stops a caster
        Damage,         ///< hits the victim
        Vanish,         ///< out of the sight of who attacks it
        Run             ///< faster for a few seconds
    };

    /// an ability of the race of a bot
    struct RacialSpell
    {
        SpellInfo const* spell = nullptr;
        SurvivalUse use = SurvivalUse::None;
        uint32_t breaks = 0;            // BreakControl: the mechanics it ends, one bit each
        bool onSelf = true;             // cast on the bot, else on its victim
    };

    /// the part of the state of a bot that belongs to this. Times are ms times, 0: never
    struct SurvivalState
    {
        uint32_t potionAt = 0;          // it looks for a potion again
        uint32_t nextPotionAt = 0;      // ... and may drink one again
        bool hasDrunk = false;          // it has drunk one in this fight
        uint32_t breakAt = 0;           // ... at what holds it
        uint32_t trinketAt = 0;         // ... at its trinkets
        uint32_t racialAt = 0;          // ... at the abilities of its race
        uint32_t buffAt = 0;            // ... for a scroll or an elixir
        uint32_t fleeUntil = 0;         // it runs until then, 0: it does not run
        uint32_t fleeLimit = 0;         // ... and no longer than that
        uint32_t fleeHealth = 0;        // its health when the run began
        uint32_t fleeAgainAt = 0;       // it does not run again before
        uint32_t fleeStepAt = 0;        // ... the next piece of the way
        uint32_t racialLevel = 0;       // the level `racials` is for
        std::vector<RacialSpell> racials;
    };

    struct SurvivalTotals
    {
        uint64_t healthItems = 0;       // potions and healthstones used
        uint64_t manaItems = 0;
        uint64_t buffItems = 0;
        uint64_t trinkets = 0;
        uint64_t racials = 0;
        uint64_t breaks = 0;            // times a bot ended a loss of control
        uint64_t flees = 0;             // times a bot ran
        uint64_t fleesSurvived = 0;     // ... and the fight ended with the bot alive
    };

    class BotSurvival
    {
    public:
        static BotSurvival& getInstance();

        /// Reads what the items are good for. Once, at the start.
        void build();

        /// One look of a bot in a fight, before it chooses its next spell. True: it runs away,
        /// nothing else is done in this step.
        bool step(Player& bot, BotState& state);

        /// Something hits the bot that it has no way to: away from it, when it is alone.
        void runFromUnreachable(Player& bot, BotState& state);

        /// A bot that is seen for the first time in this server run has a few potions of its level.
        void giveStartItems(Player& bot);

        /// True for what a bot keeps when it sells: potions and the like it may use. `kept` counts
        /// them over one visit to a vendor.
        [[nodiscard]] bool keepsItem(Player& bot, Item& item, uint32_t& kept) const;

        [[nodiscard]] SurvivalTotals getTotals() const;

    private:
        struct UsableItem
        {
            uint32_t entry = 0;
            uint32_t spellId = 0;
            uint8_t spellIndex = 0;
            SurvivalUse use = SurvivalUse::None;
            uint32_t breaks = 0;
            uint32_t amount = 0;        // health or mana it gives, in percent when isPercent
            uint32_t level = 0;
            bool isPercent = false;
            bool isTrinket = false;
            bool isPotion = false;      // shares the cooldown of the potions
            bool isPlain = false;       // a plain potion everybody may carry
        };

        static SurvivalUse classify(SpellInfo const& spell, uint32_t& breaks);

        [[nodiscard]] UsableItem const* find(Item& item) const;
        [[nodiscard]] bool mayUse(Player& bot, Item& item, UsableItem const& info) const;
        bool useItem(Player& bot, Item& item, UsableItem const& info) const;

        bool usePotion(Player& bot, SurvivalState& survival, SurvivalUse wanted);
        bool useBuff(Player& bot);
        bool useTrinket(Player& bot, SurvivalUse wanted, uint32_t held);
        void readRacials(Player& bot, SurvivalState& survival) const;
        bool useRacial(Player& bot, SurvivalState& survival, SurvivalUse wanted, Unit* victim, uint32_t held);

        void breakControl(Player& bot, SurvivalState& survival);
        void useAbilities(Player& bot, BotState& state, Unit& victim);
        [[nodiscard]] static bool mayRun(Player& bot);
        bool shouldFlee(Player& bot, BotState& state, Unit* victim) const;
        void fleeOn(Player& bot, SurvivalState& survival) const;

        std::unordered_map<uint32_t, UsableItem> m_items;
        std::vector<UsableItem> m_plainPotions;     // the highest level first
        bool m_isBuilt = false;

        std::mutex m_startMutex;
        std::unordered_set<uint32_t> m_startGiven;  // bots that had their start items in this server run

        std::atomic<uint64_t> m_healthItems = 0;
        std::atomic<uint64_t> m_manaItems = 0;
        std::atomic<uint64_t> m_buffItems = 0;
        std::atomic<uint64_t> m_trinkets = 0;
        std::atomic<uint64_t> m_racials = 0;
        std::atomic<uint64_t> m_breaks = 0;
        std::atomic<uint64_t> m_flees = 0;
        std::atomic<uint64_t> m_fleesSurvived = 0;
    };
}

#define sBotSurvival Bots::BotSurvival::getInstance()
