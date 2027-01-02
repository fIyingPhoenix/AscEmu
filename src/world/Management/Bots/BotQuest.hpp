/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

class Object;
class Player;
struct GameObjectProperties;
struct QuestProperties;

//////////////////////////////////////////////////////////////////////////////////////////
// The quests of the test bots
//
// A share of the bots that hunt alone (BotQuests.QuestPercent) does quests the way a player
// does: it walks to a quest giver near its hunting ground, takes the quests that fit its
// level, goes to where the creatures of the quest live, hunts them first and loots what the
// quest asks for, walks (or travels) to who takes the quest, picks its reward and takes the
// quests that follow. A quest without progress for BotQuests.AbandonMinutes is given up
// and not taken again by that bot in this run of the server. A bot without a quest hunts
// as the others do.
//
// Everything goes through the quest code of the core: Player::acceptQuest, the counting of
// kills and looted items that the core does for any player, QuestMgr::OnQuestFinished with
// its experience, money, reputation and items.
//
// What a bot can do is decided once, when the first bots start (the quest table):
// - kill creatures
// - collect items that creatures drop (the item the giver hands out counts as collected)
// - collect items that lie in a crate, a barrel or a plant (a game object it can open)
// - use a game object that the quest counts
// - use an item the giver handed out, a spell of its own or an emote on a creature the quest
//   names
// - talk to a friendly creature the quest counts, when a script answers there
// - walk into an area (an area trigger of the quest)
// - bring word from one npc to another: no objective, who gives and who takes the quest differ
// The giver and the taker are creatures or game objects that stand on a continent, and what
// is hunted lives on the map of the giver, not too far from it. Everything else is left
// out: quests for a group, dungeons, raids, pvp, the holidays, repeatable and timed quests,
// quests with a script or with an item that comes from somewhere else.
//
// Threads:
// - the table is made by the world thread before the first bot is in the world, and only
//   read after that
// - a bot decides and walks in its update. Taking a quest, handing it in, giving it up and
//   an area that is reached run as a task of its map, between two updates: where the quest
//   packets of a player are handled
// - what a bot gave up is remembered over its logins in a list with its own lock

namespace Bots
{
    struct BotState;
    struct SpawnRef;
    class BotWorld;

    /// most quests a bot holds, the upper end of BotQuests.MaxQuests
    inline constexpr uint32_t MaxHeldQuests = 20;
    /// most kinds of creatures a bot looks out for at once
    inline constexpr uint32_t MaxWantedCreatures = 24;

    /// a quest of the bot that is in the table
    struct HeldQuest
    {
        uint32_t questId = 0;
        uint32_t planIndex = 0;         // into the table
        uint32_t progress = 0;          // what was counted at the last look
        uint32_t progressAt = 0;        // ms time of the last progress
        uint32_t acceptedAt = 0;        // ms time at which it was taken, 0: in a login before this one
        uint8_t failures = 0;           // tries to hand it in that failed
    };

    enum class HandStage : uint8_t
    {
        None,
        Walking,        ///< to what it wants to use
        Using,          ///< opens it, or casts the spell of an item
        Looting         ///< the map takes out what is in it
    };

    /// what a bot uses right now for a quest, see BotQuestHands.cpp. Times are ms times, 0: none
    struct QuestHands
    {
        HandStage stage = HandStage::None;
        uint64_t guid = 0;
        float range = 0.0f;             // yards at which it can be used
        uint32_t spell = 0;             // 0: what opens the lock
        uint32_t item = 0;              // the spell belongs to this item
        uint32_t emote = 0;             // an emote in place of a spell
        bool isTalk = false;            // a talk in place of a spell
        uint32_t until = 0;             // the stage is given up
        uint32_t openUntil = 0;         // it kneels at the open crate until then, 0: not open
        uint32_t usedAt = 0;
        uint32_t nextAt = 0;            // the next look for something to use
        std::array<uint64_t, 8> doneGuids{};    // what it has used or did not get to
        std::array<uint32_t, 8> doneUntil{};
        uint8_t doneCursor = 0;
    };

    /// what a bot remembers of its quests, part of its state
    struct QuestState
    {
        bool decided = false;           // quester is set
        bool quester = false;           // this bot does quests
        bool synced = false;            // the quest log of the character was read
        bool clockSet = false;          // the times below are set
        bool pending = false;           // a task of the map is on its way
        bool away = false;              // on a journey to hand a quest in, far from its hunting ground
        bool atSite = false;            // stands where the creatures of its quest live
        bool hasGiver = false;          // on the way to a giver
        uint32_t nextLookAt = 0;        // ms time of the next decision
        uint32_t nextSearchAt = 0;      // ms time of the next look for a giver
        uint32_t pendingUntil = 0;      // ms time at which the task is given up
        uint32_t siteUntil = 0;         // ms time at which it moves on to the next place of the quest
        uint32_t siteCursor = 0;        // which place of the quest
        uint32_t giverIndex = 0;        // the giver it walks to
        uint32_t groundMap = 0;         // the hunting ground it comes back to
        LocationVector ground;
        uint32_t heldCount = 0;
        std::array<HeldQuest, MaxHeldQuests> held;
        uint32_t wantedCount = 0;
        std::array<uint32_t, MaxWantedCreatures> wanted = {};   // creatures that count for a quest or drop what one asks for
        std::vector<uint32_t> blacklist;    // quests the bot gave up in this run
        QuestHands hands;
    };

    /// the creature counts for a quest of the bot or drops what one asks for
    [[nodiscard]] inline bool isQuestTarget(QuestState const& quest, uint32_t creatureEntry)
    {
        for (uint32_t i = 0; i < quest.wantedCount; ++i)
        {
            if (quest.wanted[i] == creatureEntry)
                return true;
        }

        return false;
    }

    /// The quest state of a bot that looks out for creatures right now, else nullptr.
    /// Map thread, for the bot that is updated.
    [[nodiscard]] QuestState const* questTargetsOf(Player const& bot);

    struct QuestTotals
    {
        uint64_t accepted = 0;
        uint64_t completed = 0;
        uint64_t abandoned = 0;
        uint64_t handsUsed = 0;         // crates and plants emptied for a quest
    };

    class BotQuest
    {
    private:
        BotQuest() = default;
        ~BotQuest() = default;

    public:
        static BotQuest& getInstance();

        BotQuest(BotQuest&&) = delete;
        BotQuest(BotQuest const&) = delete;
        BotQuest& operator=(BotQuest&&) = delete;
        BotQuest& operator=(BotQuest const&) = delete;

        /// World thread, once: which quests a bot can do, and where.
        void build(BotWorld const& world, uint32_t levelCap);

        /// Map thread, once per decision of a bot that hunts alone, is not in a fight, has
        /// nothing to loot and is not on its way. True: the bot is busy with a quest (it
        /// was sent somewhere, or waits for a task of its map). False: it hunts and walks
        /// around where it stands.
        bool step(Player& bot, BotState& state);

        /// Map thread: an item of the backpack that a quest of the bot asks for or gave it.
        /// It is not sold.
        [[nodiscard]] bool keepsItem(Player const& bot, uint32_t itemEntry) const;

        [[nodiscard]] QuestTotals getTotals() const;

    private:
        enum class GoalKind : uint8_t
        {
            Kill,       // creatures, counted by the quest log
            Item,       // items in the bags, dropped by creatures
            Explore,    // an area to walk into
            Gather,     // items in the bags, out of game objects
            Activate,   // game objects to use, counted by the quest log
            Cast        // a spell on creatures (or on nobody), counted by the quest log
        };

        /// one thing a quest asks for
        struct Goal
        {
            GoalKind kind = GoalKind::Kill;
            uint8_t index = 0;          // of the objective in the quest
            uint32_t id = 0;            // creature entry, item entry or area trigger
            uint32_t count = 0;
            uint32_t firstTarget = 0;   // into m_targets: the creatures to hunt for it
            uint32_t targetCount = 0;
            uint32_t firstSite = 0;     // into m_sites: where they live, the nearest to the giver first
            uint32_t siteCount = 0;
            uint32_t spell = 0;         // Cast: the spell
            uint32_t item = 0;          // ... and the item it belongs to, 0: the bot knows it
            uint32_t emote = 0;         // Cast: an emote in place of a spell
            bool isTalk = false;        // Cast: a talk in place of a spell
        };

        /// a quest a bot can do
        struct QuestPlan
        {
            QuestProperties const* quest = nullptr;
            uint32_t level = 0;             // the level it is meant for
            uint32_t targetLevel = 0;       // highest level of what is hunted for it
            uint32_t teams = 0;             // who can do it
            uint32_t giverIndex = 0;        // into m_givers
            uint32_t finisherEntry = 0;
            bool finisherIsObject = false;
            uint32_t finisherMap = 0;
            LocationVector finisherPos;
            uint32_t firstGoal = 0;         // into m_goals
            uint32_t goalCount = 0;
        };

        /// who gives quests, and where it stands
        struct Giver
        {
            uint32_t entry = 0;
            bool isObject = false;
            uint32_t mapId = 0;
            LocationVector pos;
            uint32_t teams = 0;
            std::vector<uint32_t> plans;    // into m_plans
        };

        enum class Task : uint8_t
        {
            Accept,     // value: index of the giver
            Complete,   // value: index of the held quest
            Abandon,    // value: index of the held quest
            Explore,    // value: the area trigger
            Use,        // what its hands are at
            TakeLoot
        };

        /// a quest in the log of a bot when it logged in, to see over its logins that nothing moves
        struct Stall
        {
            uint32_t questId = 0;
            uint32_t progress = 0;
            uint32_t since = 0;         // unix time
        };

        /// what is kept of a bot from one login to the next
        struct Memory
        {
            std::vector<uint32_t> blacklist;
            std::vector<Stall> stalls;
        };

        /// where things of the world are, for the time the table is made
        struct Sources
        {
            std::vector<SpawnRef> const& creatures;
            std::vector<SpawnRef> const& objects;
            std::unordered_map<uint32_t, std::vector<uint32_t>> credits;    // creatures whose kill counts as the one of another
            std::unordered_map<uint32_t, std::vector<uint32_t>> droppers;   // creatures that drop an item
            std::unordered_map<uint32_t, std::vector<uint32_t>> holders;    // game objects an item lies in
        };

        bool resolveGoals(QuestPlan& plan, Giver const& giver, Sources const& sources, uint32_t levelCap);
        bool addPlaceGoal(QuestPlan& plan, Goal goal, Giver const& giver, std::vector<SpawnRef> const& spawns, std::vector<uint32_t> const& entries);
        bool addHuntGoal(QuestPlan& plan, Goal goal, Giver const& giver, std::vector<SpawnRef> const& creatures, std::vector<uint32_t> const& entries, uint32_t levelCap);

        void sync(Player& bot, QuestState& quest, uint32_t now);
        void refresh(Player& bot, QuestState& quest, uint32_t now);
        [[nodiscard]] uint32_t progressOf(Player& bot, QuestPlan const& plan) const;
        [[nodiscard]] bool isGoalDone(Player& bot, QuestPlan const& plan, Goal const& goal) const;
        /// `avoided`: asked with the memory of the bots. A quest it could take and that bots
        /// give up again and again is not taken, and `avoided` is set.
        [[nodiscard]] bool canTake(Player& bot, BotState const& state, QuestPlan const& plan, bool* avoided = nullptr) const;
        [[nodiscard]] bool searchGiver(Player& bot, BotState const& state, uint32_t& giverIndex, bool* avoided) const;
        [[nodiscard]] bool findGiver(Player& bot, BotState const& state, uint32_t& giverIndex) const;
        bool goTo(Player& bot, BotState& state, uint32_t mapId, LocationVector const& target) const;
        bool work(Player& bot, BotState& state, uint32_t now);

        // BotQuestHands.cpp
        void findOpenSpells();
        [[nodiscard]] uint32_t openSpellFor(GameObjectProperties const& properties, bool& isOpen) const;
        [[nodiscard]] bool canUseObject(uint32_t entry) const;
        [[nodiscard]] static bool isTalker(uint32_t entry, Giver const& giver, std::vector<SpawnRef> const& creatures);
        [[nodiscard]] bool isWayDangerous(Player const& bot, BotState const& state, LocationVector const& target) const;
        bool useHands(Player& bot, BotState& state, uint32_t now);
        bool reachFor(Player& bot, BotState& state, Goal const& goal, uint32_t now);
        void useTarget(Player& bot, BotState& state);
        void takeFromTarget(Player& bot, BotState& state);

        void queueTask(Player& bot, QuestState& quest, Task task, uint32_t value, uint32_t now) const;
        void runTask(Player& bot, BotState& state, Task task, uint32_t value);
        void acceptFrom(Player& bot, BotState& state, Giver const& giver, Object& object);
        void complete(Player& bot, BotState& state, uint32_t heldIndex);
        void abandon(Player& bot, BotState& state, uint32_t heldIndex);
        [[nodiscard]] Object* findObject(Player& bot, uint32_t entry, bool isObject) const;
        [[nodiscard]] uint32_t chooseReward(Player& bot, BotState const& state, QuestProperties const& quest) const;
        void hold(QuestState& quest, uint32_t questId, uint32_t planIndex, uint32_t now) const;
        void drop(QuestState& quest, uint32_t heldIndex) const;

        bool m_built = false;                   // world thread
        std::atomic<bool> m_ready = false;      // the table is made and has quests

        // the table: written once by build, then only read
        std::vector<QuestPlan> m_plans;
        std::vector<Goal> m_goals;
        std::vector<uint32_t> m_targets;
        std::vector<LocationVector> m_sites;
        BotWorld const* m_world = nullptr;
        std::unordered_map<uint32_t, uint32_t> m_openSpells;        // what opens a kind of lock
        std::vector<Giver> m_givers;
        std::unordered_map<uint32_t, uint32_t> m_planByQuest;       // quest id -> index into m_plans
        std::unordered_map<uint64_t, uint32_t> m_giverByEntry;      // entry (game objects with bit 32) -> index into m_givers
        std::unordered_map<uint64_t, std::vector<uint32_t>> m_giverCells;   // map and cell -> indexes into m_givers

        mutable std::mutex m_memoryMutex;       // m_memory. Leaf.
        std::unordered_map<uint32_t, Memory> m_memory;      // by the low guid of the bot

        std::atomic<uint64_t> m_accepted = 0;
        std::atomic<uint64_t> m_completed = 0;
        std::atomic<uint64_t> m_abandoned = 0;
        std::atomic<uint64_t> m_handsUsed = 0;
    };
}

#define sBotQuest Bots::BotQuest::getInstance()
