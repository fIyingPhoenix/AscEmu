/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <vector>

class Creature;
class Player;
struct Trainer;
struct TrainerSpell;

//////////////////////////////////////////////////////////////////////////////////////////
// What a bot learns from trainers, and where it buys its mount
//
// A bot that has gained a level knows nothing new by itself. When a trainer has something for
// it that it can pay, it goes there and buys it: the same checks, the same price and the same
// spells as for a player. What it does not have the money for is left alone.
//
// Always: the spells of its class. With BotProgress.Earned also riding, the professions it has
// chosen with their ranks and recipes, and then a mount from a vendor: there a bot is given
// nothing, see bots.conf.
//
// Everything but build() runs on the thread of the map of the bot.

namespace Bots
{
    class BotWorld;
    struct BotState;

    /// a place to go to for something the bot can pay now
    struct LessonTrip
    {
        LocationVector place;
        uint32_t entry = 0;             // the creature there, 0: nothing to go for
        uint32_t lessons = 0;           // what it could buy there
        bool isMount = false;
    };

    /// the part of the state of a bot that belongs to it. Times are ms times, 0: none
    struct TrainingState
    {
        uint32_t lookAt = 0;            // the next look for something to learn
        uint32_t lookLevel = 0;         // its level at the last one
        LessonTrip trip;
    };

    struct TrainingTotals
    {
        uint64_t trips = 0;
        uint64_t lessons = 0;
        uint64_t spentCopper = 0;
        uint64_t mounts = 0;            // bought from a vendor
    };

    class BotTraining
    {
    public:
        static BotTraining& getInstance();

        /// World thread, once: who teaches what, and where. After BotUpkeep::build(), and before
        /// the world forgets where all creatures stand.
        void build(BotWorld const& world);

        /// Where the bot could go for a lesson or a mount. Looks itself only once in a while.
        LessonTrip const& findTrip(Player& bot, BotState& state);

        /// The bot sets out (counted only).
        void noteTrip() { m_trips.fetch_add(1, std::memory_order_relaxed); }

        /// Buys what the trainers and the vendors of mounts around it have for it. Returns how
        /// many things those were.
        uint32_t learnNear(Player& bot, BotState& state);

        [[nodiscard]] TrainingTotals getTotals() const;

    private:
        struct Lesson
        {
            TrainerSpell const* spell = nullptr;
            uint16_t skill = 0;         // the skill it belongs to, 0: the class of who teaches it
        };

        struct Spot
        {
            uint32_t entry = 0;
            uint32_t mapId = 0;
            LocationVector place;
            uint32_t teams = 0;         // who it talks to
            Trainer const* trainer = nullptr;
        };

        struct LessonSet
        {
            uint32_t classId = 0;       // 0: for everybody
            std::vector<uint16_t> skills;
            std::vector<Lesson> lessons;
            std::vector<Spot> spots;
        };

        static constexpr size_t MaxSkills = 8;

        /// the skills the bot wants lessons in, 0: no more
        struct Wishes
        {
            std::array<uint16_t, MaxSkills> skills{};

            [[nodiscard]] bool contains(uint16_t skill) const;
        };

        [[nodiscard]] static Wishes wishesOf(Player& bot);
        [[nodiscard]] static bool isFor(Player const& bot, LessonSet const& set, Wishes const& wishes);
        [[nodiscard]] static bool isWanted(Player& bot, LessonSet const& set, Lesson const& lesson, Wishes const& wishes);
        [[nodiscard]] static Spot const* findNearest(Player& bot, BotState const& state, std::vector<Spot> const& spots);
        uint32_t learnFrom(Player& bot, Creature& trainer, Wishes const& wishes);

        // written once by build, then only read
        std::unordered_map<uint32_t, LessonSet> m_sets;                 // by the id of the set of spells
        std::unordered_map<uint32_t, std::vector<Spot>> m_mountVendors; // by the item

        std::atomic<uint64_t> m_trips = 0;
        std::atomic<uint64_t> m_lessons = 0;
        std::atomic<uint64_t> m_spentCopper = 0;
        std::atomic<uint64_t> m_mounts = 0;
    };
}

#define sBotTraining Bots::BotTraining::getInstance()
