/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>

class Player;
class SpellInfo;

//////////////////////////////////////////////////////////////////////////////////////////
// The bots fish
//
// A bot with the skill looks for a shore around it, walks there, takes its pole into its
// hands and casts. It waits for the bobber to move, clicks it after a moment and takes what
// is on the hook: the same spell, the same bobber and the same loot as for a player.
//
// A bot decides in its update. The cast and the click change the bobber, which everybody
// around sees: they are done by a task of the map between two updates, where the packets of
// a player are handled.

namespace Bots
{
    struct BotState;

    enum class FishingStage : uint8_t
    {
        None,
        ToWater,        // walks to the shore
        Ready,          // stands there, the next cast
        StartCast,      // the cast is started (a task of the map)
        Waiting,        // looks at the bobber
        Hooked,         // the bobber moves, the bot is about to click it
        Click           // it is clicked and the loot taken (a task of the map)
    };

    /// the part of the state of a bot that belongs to its fishing. Times are ms times, 0: none
    struct FishingState
    {
        FishingStage stage = FishingStage::None;
        uint32_t nextAt = 0;            // it looks for water again
        uint32_t stageUntil = 0;        // the stage is given up
        uint32_t clickAt = 0;
        uint32_t castsLeft = 0;
        uint32_t failures = 0;          // casts that did not work, one after the other
        LocationVector shore;           // where it stands, facing the water
        uint64_t weaponGuid = 0;        // what it had in its hands
        uint64_t offHandGuid = 0;
    };

    class BotFishing
    {
    public:
        static BotFishing& getInstance();

        /// Map thread, once per decision. mayStart: the bot has nothing else to do. True: it
        /// fishes and does nothing else.
        bool step(Player& bot, BotState& state, bool mayStart);

        [[nodiscard]] uint64_t getCaught() const { return m_caught.load(std::memory_order_relaxed); }

    private:
        bool begin(Player& bot, BotState& state);
        static void end(Player& bot, BotState& state);

        static bool findShore(Player& bot, SpellInfo const& spell, LocationVector& shore);
        static bool takePole(Player& bot, FishingState& fishing);
        static void takeWeapon(Player& bot, FishingState& fishing);

        void queueTask(Player& bot, FishingStage stage) const;
        void cast(Player& bot, FishingState& fishing) const;
        void click(Player& bot, BotState& state);

        std::atomic<uint64_t> m_caught = 0;
    };
}

#define sBotFishing Bots::BotFishing::getInstance()
