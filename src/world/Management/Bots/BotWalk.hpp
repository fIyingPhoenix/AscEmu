/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotRoutes.hpp"
#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// Long walks of the bots
//
// BotRoutes says which way leads to a far place, this walks it: from gate to gate with the
// path finder of the core, over a step, and up or down with an elevator. At an elevator a
// bot waits for the platform, walks onto it, goes up with it and leaves it on top, in the
// rhythm in which the clients show the elevator.
//
// Everything runs on the thread of the map of the bot.

namespace Bots
{
    enum class WalkStep : uint8_t
    {
        Busy,       ///< it is on its way
        NoRoad,     ///< nothing is known about the ground here: the caller walks in its own way
        Blocked     ///< no way on foot leads there, or the bot does not get ahead
    };

    enum class RideStage : uint8_t
    {
        None,
        Boarding,   ///< walks onto the platform
        Waiting,    ///< stands on it, it has not left yet
        Moving      ///< goes up or down
    };

    /// the part of the state of a bot that belongs to its long walks. Times are ms times, 0: none
    struct WalkState
    {
        uint32_t mapId = 0;
        LocationVector goal;
        std::vector<RouteLeg> legs;     // the way to it
        size_t leg = 0;                 // the next one
        bool isPlanned = false;
        uint8_t failures = 0;           // how often it did not get ahead on this way

        uint32_t retryAt = 0;           // no way was found: not looked for again before this

        LocationVector mark;            // where it was when it last got ahead
        uint32_t markedAt = 0;
        uint32_t steppedAt = 0;         // the last step of a walk

        RideStage ride = RideStage::None;
        uint32_t rideAt = 0;            // it came to the elevator
    };

    struct WalkTotals
    {
        uint64_t routes = 0;            // ways that were looked for and found
        uint64_t noWay = 0;             // ... and not found
        uint64_t rides = 0;             // rides with an elevator
        uint64_t stuck = 0;             // the bot did not get ahead and looked for another way
        uint64_t givenUp = 0;           // ... and the other ways did not help
    };

    class BotWalk
    {
    public:
        static BotWalk& getInstance();

        /// Begins to read the navigation tiles (world thread, after the world database is loaded).
        void build();
        void shutdown();

        /// One step of a walk to a place on the map of the bot. The caller looks itself whether
        /// the bot has arrived and whether it may move.
        WalkStep step(Player& bot, WalkState& walk, LocationVector const& target, uint32_t moveId);

        /// The last order of a walk is still carried out: this is no pause of it.
        static void keep(WalkState& walk);

        /// One stretch straight to a place, around what is in the way. False: no ground is known there.
        static bool walkToward(Player& bot, LocationVector const& place, uint32_t moveId);

        [[nodiscard]] WalkTotals getTotals() const;

    private:
        RoadReach plan(Player& bot, WalkState& walk, LocationVector const& target, uint32_t now);
        WalkStep fail(Player& bot, WalkState& walk, uint32_t now);
        WalkStep rideStep(Player& bot, WalkState& walk, RouteLeg const& leg, uint32_t moveId, uint32_t now);

        std::atomic<uint64_t> m_routes = 0;
        std::atomic<uint64_t> m_noWay = 0;
        std::atomic<uint64_t> m_rides = 0;
        std::atomic<uint64_t> m_stuck = 0;
        std::atomic<uint64_t> m_givenUp = 0;
    };
}

#define sBotWalk Bots::BotWalk::getInstance()
