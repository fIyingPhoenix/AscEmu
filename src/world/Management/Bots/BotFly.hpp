/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>

class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// Bots on a flying mount
//
// On a long way a bot that has a flying mount and may use it here takes it when that gets it
// there sooner, with the cast, the climb and the landing. It goes straight up, flies over what
// is ahead and lands on open ground next to its goal, the rest is for its feet. Only where the
// core lets a player cast the mount: not where flying is forbidden, and it lands before such a
// place. When it loses the mount in the air it falls, and the fall hurts as it would a player.
//
// Runs on the thread of the map of the bot.

namespace Bots
{
    struct BotState;

    enum class FlyStage : uint8_t
    {
        None,
        Mounting,   ///< on the ground, casts the mount
        Flying,
        Landing,
        Falling
    };

    /// the part of the state of a bot that belongs to its flying mount. Times are ms times, 0: none
    struct FlyState
    {
        FlyStage stage = FlyStage::None;
        uint32_t mapId = 0;
        LocationVector goal;            // where it wants to be
        LocationVector landing;         // ... and where it comes down
        bool hasLanding = false;        // the ground there was looked at
        LocationVector legEnd;
        uint32_t until = 0;             // it lands at the latest
        uint32_t waitSince = 0;         // nothing is known about the ground ahead yet
        uint8_t blocked = 0;            // times something was in its way
        uint32_t closedUntil = 0;       // does not fly before this

        bool isWorthIt = false;         // what was decided last, for decidedGoal
        LocationVector decidedGoal;
        uint32_t decidedAt = 0;
        bool isGroundChecked = false;   // after its login: it does not hang in the air
    };

    struct FlyTotals
    {
        uint64_t flights = 0;
        uint64_t landed = 0;
        uint64_t falls = 0;
    };

    class BotFly
    {
    public:
        static BotFly& getInstance();

        /// At every decision. True: the bot is in the air, nothing else is decided.
        bool step(Player& bot, BotState& state);

        /// It may take its flying mount here and now.
        [[nodiscard]] static bool canFly(Player& bot, BotState const& state);

        /// It would be at the place sooner by air.
        [[nodiscard]] bool isWorthIt(Player& bot, BotState& state, LocationVector const& goal) const;

        /// On the ground, on the way to a place: gets on the mount and takes off. False: on foot.
        bool begin(Player& bot, BotState& state, LocationVector const& goal);

        [[nodiscard]] static bool isInAir(FlyState const& fly) { return fly.stage > FlyStage::Mounting; }

        [[nodiscard]] FlyTotals getTotals() const;

    private:
        void flyOn(Player& bot, FlyState& fly, uint32_t now) const;
        void land(Player& bot, FlyState& fly, uint32_t now, bool isGivenUp) const;
        void fall(Player& bot, FlyState& fly);

        std::atomic<uint64_t> m_flights = 0;
        std::atomic<uint64_t> m_landed = 0;
        std::atomic<uint64_t> m_falls = 0;
    };
}

#define sBotFly Bots::BotFly::getInstance()
