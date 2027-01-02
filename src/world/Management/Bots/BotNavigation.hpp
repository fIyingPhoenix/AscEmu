/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <span>

//////////////////////////////////////////////////////////////////////////////////////////
// What a bot decides on its way, without the world around it
//
// - what gets it there sooner: its feet or its mount, the ground or a flight (TravelClock)
// - whether it gets ahead at all, and what it does when it does not (ProgressWatch)
// - which places it has given up, and for how long it leaves them alone (FailedPlaces)
//
// Nothing here knows a player, a map or a clock: every number is handed in. That keeps the
// rules the same for every caller, and they are tested without a server (tests/navigation).

namespace Bots
{
    struct NavPoint
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
    };

    //////////////////////////////////////////////////////////////////////////////////////////
    // Time

    constexpr uint32_t DefaultMountTime = 3000;     // ms for a mount after a landing, when it sat on one before

    /// How fast a bot is right now, in yards a second. Times are ms.
    struct TravelClock
    {
        float walkSpeed = 7.0f;         // on its feet
        float rideSpeed = 0.0f;         // on its mount, 0: it has none or may not use it here
        uint32_t mountTime = 0;         // until it sits on it, 0: it sits on it already
        uint32_t minGain = 0;           // what a change has to save to be worth it

        /// ms on its feet
        [[nodiscard]] uint32_t walkTime(float distance) const;

        /// the mount gets it there sooner, with the time it takes to get on it
        [[nodiscard]] bool isRideFaster(float distance) const;

        /// ms with what is faster
        [[nodiscard]] uint32_t travelTime(float distance) const;
    };

    /// what a flying mount costs
    struct FlyClock
    {
        float speed = 0.0f;             // yards a second in the air, 0: it has none
        uint32_t mountTime = 0;         // ms for the cast
        uint32_t minGain = 0;

        /// ms with the cast, the climb and the way down
        [[nodiscard]] uint32_t flyTime(float distance, float height) const;

        [[nodiscard]] bool isFaster(uint32_t groundTime, float distance, float height) const;
    };

    /// the next piece of a flight
    struct FlyLeg
    {
        bool isRise = false;            // straight up to the height first
        float length = 0.0f;            // yards ahead, 0: nothing is known about the ground ahead
        float height = 0.0f;            // where it ends
    };

    /// `surface`: the height of what is below the way, every `step` yards from where the bot is.
    /// It ends as far above all of it as `clearance`, and is never below half of that on its way.
    [[nodiscard]] FlyLeg chooseLeg(float ownHeight, std::vector<float> const& surface, float step, float clearance, float maxLength);

    /// Under water: time to come up. `breathLeft`: ms until it drowns. `swimSpeed`: yards a second.
    [[nodiscard]] bool mustSurface(uint32_t breathLeft, float depth, float swimSpeed);

    /// Its breath is enough for the way down to a place, something to do there and the way up.
    [[nodiscard]] bool canDive(uint32_t breathLeft, float way, float depth, float swimSpeed);

    /// one flight master a bot can start at, and one it can land at
    struct FlightStop
    {
        uint16_t node = 0;
        float distance = 0.0f;          // on the ground from the bot, or to its goal
    };

    struct FlightChoice
    {
        bool isFaster = false;
        uint16_t from = 0;
        uint16_t to = 0;
        uint32_t time = 0;              // ms from door to door
        uint32_t groundTime = 0;        // ms without a flight
    };

    constexpr uint32_t NoFlight = 0xFFFFFFFF;

    /// The pair of flight masters that gets a bot to its goal soonest. `flightTime(from, to)`
    /// answers the ms in the air, NoFlight when there is no such flight for it. Both lists are
    /// sorted by distance: the search ends where the ground alone takes longer than the best.
    template <typename FlightTime>
    FlightChoice chooseFlight(TravelClock const& clock, float groundDistance, std::span<FlightStop const> starts, std::span<FlightStop const> ends, uint32_t talkTime, FlightTime&& flightTime)
    {
        FlightChoice choice;
        choice.groundTime = clock.travelTime(groundDistance);

        uint32_t best = choice.groundTime > clock.minGain ? choice.groundTime - clock.minGain : 0;
        for (FlightStop const& start : starts)
        {
            const uint32_t startTime = clock.travelTime(start.distance) + talkTime;
            if (startTime >= best)
                break;

            for (FlightStop const& end : ends)
            {
                // (it lands on its feet)
                TravelClock landed = clock;
                if (landed.mountTime == 0 && landed.rideSpeed > 0.0f)
                    landed.mountTime = DefaultMountTime;

                const uint32_t groundTime = startTime + landed.travelTime(end.distance);
                if (groundTime >= best)
                    break;

                if (start.node == end.node)
                    continue;

                const uint32_t airTime = flightTime(start.node, end.node);
                if (airTime == NoFlight || airTime >= best - groundTime)
                    continue;

                best = groundTime + airTime;
                choice.isFaster = true;
                choice.from = start.node;
                choice.to = end.node;
                choice.time = best;
            }
        }

        return choice;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Getting ahead

    enum class WalkAdvice : uint8_t
    {
        GoOn,
        Steer,          ///< the order again, a little to the side
        Replan,         ///< look for the way from here again
        Avoid,          ///< ... and leave out the step or gate it stands at
        Retreat,        ///< back to where it last got ahead, then look again
        GiveUp
    };

    enum class WalkFailure : uint8_t
    {
        None,
        NoRoute,        ///< no way on foot leads there
        Standing,       ///< it did not move
        Circling,       ///< it moved between places it had been at
        TooLong         ///< it took much longer than the way should
    };

    struct WatchRules
    {
        uint32_t steerAfter = 2000;     // ms without getting ahead
        uint32_t replanAfter = 5000;
        uint32_t avoidAfter = 10000;
        uint32_t retreatAfter = 20000;
        uint8_t maxRecoveries = 5;      // ... of these for one goal
    };

    /// Watches one walk. What counts is the way that is left, not that the bot moves: one that
    /// walks to and fro between two places stands still for it. A bot on ground it has not been
    /// on may be on a way around something, its time counts only in part.
    class ProgressWatch
    {
    public:
        /// A new goal. `expectedTime`: ms the way should take.
        void start(float remaining, uint32_t expectedTime);

        /// The way was looked for again: what is left may be more now. What was tried stays counted.
        void restart(float remaining);

        /// The goal itself has moved: what is left is measured anew. A bot that runs after it gets
        /// ahead, also when it does not come nearer. One that stands does not.
        void follow(NavPoint const& own, float remaining);

        /// One look. `elapsed`: ms since the last one in which the bot walked (no fight, no rest).
        WalkAdvice update(NavPoint const& own, float remaining, uint32_t elapsed, WatchRules const& rules);

        /// time that is no walking: a ride with an elevator, a wait
        void skip(NavPoint const& own);

        [[nodiscard]] WalkFailure getFailure() const { return m_failure; }
        [[nodiscard]] uint8_t getRecoveries() const { return m_recoveries; }
        [[nodiscard]] uint32_t getStall() const { return m_stall; }

        /// where the bot last got ahead
        [[nodiscard]] NavPoint const& getSafePlace() const { return m_safePlace; }
        [[nodiscard]] bool hasSafePlace() const { return m_hasSafePlace; }

        /// The way ends here (a door that stays shut, an elevator that does not come): counts as a
        /// recovery. Avoid: another way, GiveUp: it was the last one.
        WalkAdvice fail(WatchRules const& rules);

    private:
        bool noteCell(NavPoint const& own, uint32_t elapsed);
        WalkAdvice recover(WalkAdvice advice, WatchRules const& rules);

        static constexpr size_t TrailLength = 64;

        struct Cell
        {
            int16_t x = 0;
            int16_t y = 0;
            int16_t z = 0;

            bool operator==(Cell const&) const = default;
        };

        std::array<Cell, TrailLength> m_trail{};    // the last places since it got ahead
        size_t m_trailCount = 0;
        size_t m_trailNext = 0;
        Cell m_cell;
        uint32_t m_cellTime = 0;        // ms in it
        bool m_isCellNew = false;

        NavPoint m_last;
        NavPoint m_safePlace;
        float m_best = 0.0f;            // the least that was left
        float m_recoveredAt = 0.0f;     // what was left at the last recovery
        uint32_t m_stall = 0;           // ms
        uint32_t m_detour = 0;          // ms on new ground without getting ahead, not yet counted
        uint32_t m_walked = 0;          // ms
        uint32_t m_limit = 0;
        uint32_t m_circled = 0;         // ms of the stall in which it moved
        uint8_t m_stage = 0;
        uint8_t m_recoveries = 0;
        bool m_hasLast = false;
        bool m_hasSafePlace = false;
        WalkFailure m_failure = WalkFailure::None;
    };

    //////////////////////////////////////////////////////////////////////////////////////////
    // Places that were given up

    /// Every failure at a place doubles the time until it is tried again. A place that is asked
    /// for a little to the side is the same place.
    class FailedPlaces
    {
    public:
        /// returns the ms until it is tried again
        uint32_t add(uint32_t mapId, NavPoint const& place, WalkFailure failure, uint32_t now);

        [[nodiscard]] bool isClosed(uint32_t mapId, NavPoint const& place, uint32_t now) const;

        /// The bot got there.
        void remove(uint32_t mapId, NavPoint const& place);

        [[nodiscard]] size_t size() const { return m_count; }
        [[nodiscard]] WalkFailure getLastFailure() const { return m_lastFailure; }

    private:
        static constexpr size_t MaxPlaces = 16;

        struct Entry
        {
            uint32_t mapId = 0;
            NavPoint place;
            uint32_t failedAt = 0;
            uint32_t pause = 0;         // ms
            uint8_t failures = 0;
        };

        [[nodiscard]] size_t find(uint32_t mapId, NavPoint const& place) const;

        std::array<Entry, MaxPlaces> m_places{};
        size_t m_count = 0;
        WalkFailure m_lastFailure = WalkFailure::None;
    };
}
