/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotStock.hpp"
#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Creature;
class Player;
class SpellInfo;
struct Loot;

//////////////////////////////////////////////////////////////////////////////////////////
// The professions of the test bots
//
// A bot has up to two primary professions, decided from its number and its class: one that
// gathers (mining, herbalism, skinning) and one that makes things out of what was gathered
// (blacksmithing, engineering, jewelcrafting, alchemy, inscription, leatherworking,
// tailoring). BotProfessions.GatherPercent and CraftPercent say how many bots have one.
//
// Besides, SecondaryPercent of the bots learn cooking, first aid and fishing. They make
// bandages and meals in a town like a crafter, on a fire they light themselves when there is
// none. How they fish is in BotFishing.hpp.
//
// When a bot is set up it learns its professions the way a trainer teaches them: the ranks
// its level allows, a skill value that fits its level, the recipes of the trainers up to
// that value, and the tools the spells ask for. From there on the skill grows by use, and
// every visit to a town teaches what the new value allows.
//
// - a bot that hunts and sees a node it can use walks to it and casts its gathering spell
//   on it. The loot of the node is taken like the loot of a corpse.
// - a skinner skins what it or its party killed, after the corpse was looted
// - in a town a crafter makes what its bags have the reagents for, before it goes to the
//   auction house and the vendor: the recipe with the highest required skill first, one
//   that can still raise the skill before one that cannot. A recipe that needs an anvil or
//   a forge is made at the next one.
//
// Everything goes through the spells, the skills and the loot of the core. What a bot
// gathers and makes is in its bags like any other item: equipment that is better is put
// on, the rest goes to the auction house and the vendor.
//
// What is in the lists (recipes, ranks, nodes, tools, anvils) is read once when the server
// starts, from the trainers, the spells and the game objects of the world database, and
// only read after that.
//
// Threads:
// - a bot decides and walks in its update. The cast on a node or a corpse is started, and
//   the loot is taken, by a task of its map between two updates: where the packets of a
//   player are handled
// - crafting changes only the bot and is done in its update, like its fights

namespace Bots
{
    struct BotState;

    /// what a bot does at a node or a corpse (ProfessionState::stage)
    enum class GatherStage : uint8_t
    {
        None,
        ToTarget,       // walks to the node or the corpse
        StartCast,      // stands at it, the cast is started (a task of the map)
        Casting,        // casts
        TakeLoot        // the loot window is open, the loot is taken (a task of the map)
    };

    /// what a crafter does in a town (ProfessionState::craft)
    enum class CraftStage : uint8_t
    {
        None,
        Begin,          // has arrived: the trainer first
        Pick,           // looks for a recipe it has the reagents for
        ToFocus,        // walks to the anvil or the forge of the recipe
        Lighting,       // lights a fire to cook on
        Casting         // makes the item
    };

    /// what a bot remembers of its professions, part of its state
    struct ProfessionState
    {
        bool checked = false;                   // the professions were looked at in this session
        uint16_t gatherSkill = 0;               // skill line of its gathering profession, 0: none
        uint16_t craftSkill = 0;                // skill line of its crafting profession, 0: none
        bool hasSecondary = false;              // has cooking, first aid or fishing
        SpellInfo const* gatherSpell = nullptr; // what it casts on a node or on a corpse

        // a node or a corpse
        GatherStage stage = GatherStage::None;
        bool targetIsCorpse = false;
        uint64_t targetGuid = 0;
        LocationVector targetPos;
        bool walking = false;                   // the way to it was asked for
        uint32_t stageUntil = 0;                // ms time at which the bot gives it up
        uint32_t openUntil = 0;                 // ms time until which it kneels at the open node, 0: not open
        uint32_t scanAt = 0;                    // ms time of the next look for a node
        uint64_t skinGuid = 0;                  // a corpse it may skin
        uint32_t skinUntil = 0;                 // ms time until which it tries to
        uint64_t skipped[4] = {};               // nodes it could not use
        uint8_t skipCursor = 0;

        // a town
        CraftStage craft = CraftStage::None;
        uint32_t craftUntil = 0;                // ms time at which the bot stops crafting
        uint32_t craftsLeft = 0;
        uint32_t craftSpell = 0;                // the recipe it makes
        uint32_t craftItem = 0;                 // what the recipe makes
        uint32_t craftItemCount = 0;            // ... and how many of it the bot had before
        uint32_t failedSpell = 0;               // a recipe that did not work in this visit
        LocationVector focusPos;                // the anvil or forge it walks to
        LocationVector firePos;                 // the fire it has lit
        uint32_t fireUntil = 0;                 // ms time until which it uses it, 0: none

        // a bot in a city
        bool clockSet = false;                  // nextCityCraftAt is set
        uint32_t nextCityCraftAt = 0;           // ms time of its next look at its recipes
        std::vector<uint32_t> missing;          // what its recipes need and its bags lack, sorted
        uint32_t missingAt = 0;                 // ms time of the next look at that
    };

    struct ProfessionTotals
    {
        uint64_t gathered = 0;      // nodes the bots gathered
        uint64_t skinned = 0;       // corpses the bots skinned
        uint64_t crafted = 0;       // casts of a recipe that made an item
    };

    class BotProfession
    {
    private:
        BotProfession() = default;
        ~BotProfession() = default;

    public:
        static BotProfession& getInstance();

        BotProfession(BotProfession&&) = delete;
        BotProfession(BotProfession const&) = delete;
        BotProfession& operator=(BotProfession&&) = delete;
        BotProfession& operator=(BotProfession const&) = delete;

        /// World thread, once, after the world database is loaded: the ranks and recipes of
        /// the trainers, the nodes, the tools, the anvils and forges.
        void build();

        /// no bot starts something new after this (server shutdown)
        void shutdown();

        /// Map thread, once per session of a bot when it is set up for its level: teaches
        /// the professions of the bot and finds out what it can do with them.
        void prepare(Player& bot, BotState& state) const;

        /// The materials the next recipes of the bot need, for one visit to a town.
        [[nodiscard]] StockList wantedMaterials(Player const& bot, BotState const& state) const;

        /// the professions this bot is to learn, 0: none
        [[nodiscard]] std::array<uint16_t, 5> wantedSkills(Player const& bot) const;

        /// Map thread: what the recipes of the bot still need, looked at again every few minutes.
        void updateMissing(Player& bot, BotState& state) const;

        /// The creature often drops something of that.
        [[nodiscard]] bool dropsMissing(ProfessionState const& profession, uint32_t creatureEntry) const;

        /// Map thread, the bot has killed that creature: a skinner remembers it.
        void onKill(Player& bot, BotState& state, Creature& creature) const;

        /// Map thread, once per decision of a bot that hunts, is not in a fight and has
        /// nothing to loot. True: the bot is busy with a node or a corpse.
        bool gatherStep(Player& bot, BotState& state);

        /// Map thread, the bot has arrived in a town: it starts with its crafting.
        void beginVisit(Player& bot, BotState& state) const;

        /// Map thread, a bot that stands in a city: starts with its crafting when it is
        /// time for it.
        void beginCityVisit(Player& bot, BotState& state) const;

        /// Map thread, once per decision while the bot crafts. True: the bot is busy with
        /// it. False: it is done, what is in the bags is for the auction house and the vendor.
        bool craftStep(Player& bot, BotState& state);

        /// The bot needs this item for a profession it has: it does not sell it.
        [[nodiscard]] bool isKeptTool(BotState const& state, uint32_t itemEntry) const;

        /// The bot takes what is in the open loot window, rolls for what the party rolls for.
        void takeItems(Player& bot, BotState& state, Loot& loot) const;

        [[nodiscard]] ProfessionTotals getTotals() const;

    private:
        /// a rank of a profession as a trainer teaches it
        struct Rank
        {
            uint16_t step = 0;              // 1: apprentice, 2: journeyman, ...
            uint32_t requiredLevel = 0;
            uint32_t requiredSkill = 0;     // of the same profession
            uint32_t castSpell = 0;         // cast on the player by the trainer, 0: none
            uint32_t learnSpell = 0;        // ... or added to the player
        };

        /// a recipe of a trainer: reagents in, an item out
        struct Recipe
        {
            SpellInfo const* spell = nullptr;
            uint32_t requiredSkill = 0;
            uint32_t requiredLevel = 0;
            uint32_t grey = 0;              // from this skill value on it teaches nothing
            uint32_t item = 0;              // what it makes
            uint32_t focus = 0;             // the spell focus it needs, 0: none
            bool needsTools = false;
        };

        struct Tool
        {
            uint32_t item = 0;
            uint32_t fromSkill = 0;         // a spell of this skill value is the first that asks for it
        };

        struct Profession
        {
            std::vector<Rank> ranks;                    // by step
            std::vector<Recipe> recipes;                // by required skill, the highest first
            std::vector<SpellInfo const*> gatherSpells; // on a node or a corpse, the newest first
            std::vector<Tool> tools;                    // by fromSkill
        };

        /// what a game object entry is as a node
        struct Node
        {
            uint16_t skill = 0;
            uint32_t requiredSkill = 0;
        };

        /// where a spell focus stands (an anvil, a forge)
        struct FocusSpot
        {
            uint32_t mapId = 0;
            LocationVector pos;
        };

        [[nodiscard]] Profession const* professionOf(uint16_t skill) const;

        void findReagentDrops();
        void choose(Player const& bot, uint16_t& gatherSkill, uint16_t& craftSkill) const;
        [[nodiscard]] bool hasSecondarySkills(Player const& bot) const;
        bool learn(Player& bot, uint16_t skill, uint32_t wantedValue) const;
        void train(Player& bot, uint16_t skill, uint32_t wantedValue) const;
        [[nodiscard]] SpellInfo const* gatherSpellOf(Player const& bot, uint16_t skill) const;

        bool findNode(Player& bot, ProfessionState& profession) const;
        void resetGather(ProfessionState& profession, bool skipTarget) const;
        void queueGatherTask(Player& bot, GatherStage stage) const;
        void startCast(Player& bot, BotState& state);
        void takeLoot(Player& bot, BotState& state);

        [[nodiscard]] Recipe const* pickRecipe(Player& bot, ProfessionState const& profession, FocusSpot const*& focus, bool& needsFire) const;
        [[nodiscard]] FocusSpot const* nearestFocus(Player const& bot, uint32_t focus) const;

        std::atomic<bool> m_built = false;
        std::atomic<bool> m_stopped = false;

        // written once by build, then only read
        std::unordered_map<uint16_t, Profession> m_professions;         // by skill line
        std::unordered_map<uint32_t, Node> m_nodes;                     // by game object entry
        std::unordered_map<uint32_t, std::vector<FocusSpot>> m_focusSpots;  // by spell focus
        SpellInfo const* m_fireSpell = nullptr;                         // lights a cooking fire
        std::unordered_map<uint32_t, std::vector<uint32_t>> m_reagentDrops; // what a creature often drops for a recipe, sorted
        std::unordered_set<uint32_t> m_toolItems;                       // every item a bot gets as a tool

        std::atomic<uint64_t> m_gathered = 0;
        std::atomic<uint64_t> m_skinned = 0;
        std::atomic<uint64_t> m_crafted = 0;
    };
}

#define sBotProfession Bots::BotProfession::getInstance()
