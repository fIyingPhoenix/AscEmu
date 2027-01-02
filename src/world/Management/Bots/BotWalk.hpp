/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotNavigation.hpp"
#include "BotRoutes.hpp"
#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string_view>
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
// A walk is watched (ProgressWatch): what counts is the way that is left. A bot that does not
// get ahead steps to the side, looks for the way again, leaves out the gate it stands at and
// goes back a little, in this order. When nothing helps the place is given up for a while and
// the caller is told. It is never put somewhere else to get free.
//
// Everything runs on the thread of the map of the bot.

namespace Bots
{
    enum class WalkStep : uint8_t
    {
        Busy,       ///< it is on its way
        Blocked     ///< the place is given up: no way on foot leads there, or the bot did not get ahead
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
        bool hasGoal = false;
        uint32_t mapId = 0;
        LocationVector goal;
        LocationVector target;          // the same, where it is now: a goal may move a little
        std::vector<RouteLeg> legs;     // the way to it
        std::vector<float> lengths;     // yards from the end of each leg to the goal
        size_t leg = 0;                 // the next one
        bool isPlanned = false;
        std::shared_ptr<RouteSearch const> search;  // the way is looked for, it waits for the answer
        bool isSearchNew = false;       // ... for a new goal
        bool isOnRoad = false;          // the legs are known, else it walks straight to the goal

        uint32_t replanAt = 0;          // stands on no known ground: the way is looked for again then
        uint32_t orderAt = 0;           // no order to move before this

        ProgressWatch watch;
        FailedPlaces failed;
        WalkAdvice advice = WalkAdvice::GoOn;       // of the looks while it moved
        std::vector<LocationVector> avoided;        // where it did not get through on this walk
        LocationVector mark;            // where it was at the last look
        uint32_t watchedAt = 0;
        uint32_t retreatUntil = 0;      // it goes back to where it last got ahead
        uint32_t startedAt = 0;
        uint32_t expectedTime = 0;      // ms

        RideStage ride = RideStage::None;
        uint32_t rideAt = 0;            // it came to the elevator
    };

    /// A short walk: to a victim, a corpse, a plant, the one it follows. Watched like a long one,
    /// but what is given up is the thing it walks to and not the place.
    struct ShortWalk
    {
        uint64_t key = 0;               // what it walks to
        LocationVector goal;            // where that was at the last look
        ProgressWatch watch;
        WalkAdvice advice = WalkAdvice::GoOn;       // not followed yet
        uint32_t lookedAt = 0;
        uint32_t holdUntil = 0;         // it makes a step to the side or back: no other order before
        std::array<uint64_t, 8> closedKeys{};
        std::array<uint32_t, 8> closedUntil{};
        uint8_t nextClosed = 0;
    };

    struct WalkTotals
    {
        uint64_t routes = 0;            // ways that were looked for and found
        uint64_t noWay = 0;             // ... and not found
        uint64_t rides = 0;             // rides with an elevator
        uint64_t walks = 0;             // places it set out to
        uint64_t arrived = 0;
        uint64_t steered = 0;           // did not get ahead: stepped to the side
        uint64_t replanned = 0;         // ... looked for the way again
        uint64_t avoided = 0;           // ... left out the gate it stood at
        uint64_t retreated = 0;         // ... went back
        uint64_t standing = 0;          // given up: it did not move
        uint64_t circling = 0;          // ... it walked around at the same places
        uint64_t tooLong = 0;           // ... it took much longer than it should
        uint64_t shortClosed = 0;       // short walks given up
        uint64_t expectedSeconds = 0;   // of the walks that arrived
        uint64_t actualSeconds = 0;
        uint64_t searches = 0;
        uint64_t planMicroseconds = 0;  // all searches for a way together
        uint64_t slowestPlan = 0;       // us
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
        static void keep(Player& bot, WalkState& walk);

        /// The bot is at the place it walked to.
        void arrive(Player& bot, WalkState& walk, LocationVector const& target);

        /// The place was given up a while ago: no trip there now.
        [[nodiscard]] static bool isClosed(WalkState const& walk, uint32_t mapId, LocationVector const& place);

        /// Yards it still has to walk to a place, along the road when it is on its way there.
        [[nodiscard]] static float getRemaining(Player const& bot, WalkState const& walk, LocationVector const& target);

        [[nodiscard]] static std::string_view nameOf(WalkFailure failure);

        /// One step of a short walk. `key` names what the bot walks to (a guid, or keyOf a place).
        /// Called at every decision, also while the bot moves, else nothing is watched. An order is
        /// given only when `mayOrder`. Blocked: no way there, it is left alone for a while.
        /// `goal`: where it is, when `place` is only a place next to it.
        WalkStep approach(Player& bot, ShortWalk& walk, uint64_t key, LocationVector const& place, uint32_t moveId, bool mayOrder, LocationVector const* goal = nullptr);

        [[nodiscard]] static bool isClosed(ShortWalk const& walk, uint64_t key);
        [[nodiscard]] static uint64_t keyOf(LocationVector const& place);

        /// One stretch straight to a place, around what is in the way. False: the path
        /// finder knows no way there, the bot has no new order.
        static bool walkToward(Player& bot, LocationVector const& place, uint32_t moveId);

        [[nodiscard]] WalkTotals getTotals() const;

    private:
        void plan(Player& bot, WalkState& walk, bool isNew, uint32_t now);
        WalkStep settle(Player& bot, WalkState& walk, uint32_t now);
        void begin(Player& bot, WalkState& walk, uint32_t now);
        WalkStep close(Player& bot, WalkState& walk, WalkFailure failure, uint32_t now);
        WalkStep follow(Player& bot, WalkState& walk, WalkAdvice advice, uint32_t moveId, uint32_t now);
        WalkStep fail(Player& bot, WalkState& walk, uint32_t moveId, uint32_t now);
        WalkStep rideStep(Player& bot, WalkState& walk, RouteLeg const& leg, uint32_t moveId, uint32_t now);

        std::atomic<uint64_t> m_routes = 0;
        std::atomic<uint64_t> m_noWay = 0;
        std::atomic<uint64_t> m_rides = 0;
        std::atomic<uint64_t> m_walks = 0;
        std::atomic<uint64_t> m_arrived = 0;
        std::atomic<uint64_t> m_steered = 0;
        std::atomic<uint64_t> m_replanned = 0;
        std::atomic<uint64_t> m_avoided = 0;
        std::atomic<uint64_t> m_retreated = 0;
        std::atomic<uint64_t> m_standing = 0;
        std::atomic<uint64_t> m_circling = 0;
        std::atomic<uint64_t> m_tooLong = 0;
        std::atomic<uint64_t> m_shortClosed = 0;
        std::atomic<uint64_t> m_expectedSeconds = 0;
        std::atomic<uint64_t> m_actualSeconds = 0;
        std::atomic<uint64_t> m_searches = 0;
        std::atomic<uint64_t> m_planMicroseconds = 0;
        std::atomic<uint64_t> m_slowestPlan = 0;
    };
}

#define sBotWalk Bots::BotWalk::getInstance()
