/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotNavigation.hpp"
#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>
#include <string_view>
#include <unordered_map>
#include <vector>

class Player;
class WorldMap;

//////////////////////////////////////////////////////////////////////////////////////////
// How a test bot gets to a far place, the way a player does:
//
// - a short way on its continent: on foot or on its mount
// - a long way on its continent: what gets it there soonest from door to door. On the ground,
//   or to a flight master, a flight over the flight paths of the game and the rest on the
//   ground, or with its hearthstone when its home is near the place
// - a flight master it passes and does not know yet: it goes there and learns the node. It
//   flies only to nodes it knows
// - to another continent: to the dock, onto the boat or zeppelin when it lies there, along
//   with it over the change of map, off at the other dock
// - between continents that a portal joins (the Dark Portal): on foot into its area trigger
//
// The network (flight paths, docks, portals) is built once from the data of the game and only
// read after that. A journey is a small state machine in the state of the bot: it is stepped
// with the decisions of the bot and tells the bot manager what to do next. Everything that
// changes something other than the bot itself (the passengers of a ship, the start of a
// flight) is done by the thread of the map between two updates.

namespace Bots
{
    class BotWorld;

    enum class TravelStage : uint8_t
    {
        None,           // nothing decided yet
        WalkToDest,     // the last stretch
        WalkToMaster,   // to the flight master
        AskFlight,      // the flight was asked for
        Flying,
        WalkToDock,
        WaitShip,       // at the dock, the ship is somewhere else
        Boarding,       // the ship lies at the dock, the step onto it was asked for
        Riding,
        Leaving,        // the step off the ship was asked for
        WalkToPortal,
        AskLearn,       // at a flight master it did not know
        WalkToLearn,
        AskHearth,      // uses its hearthstone
        AskPortal       // the step into the portal was asked for
    };

    /// what the bot manager has to do after a step of a journey
    enum class TravelStep : uint8_t
    {
        Arrived,        // the bot is there
        Walk,           // walk or ride on to TravelState::walkTarget
        Busy,           // stand still: it waits, flies or is on a ship
        Hearth,         // use the hearthstone
        Portal,         // walk into the area trigger TravelState::triggerId
        Teleport,       // no way: the old teleport
        Stuck           // no way and no teleport allowed
    };

    /// what a bot can travel with right now
    struct TravelMeans
    {
        TravelClock clock;
        bool canHearth = false;             // the hearthstone is ready and its home is on this map
        LocationVector hearthPlace;
    };

    /// the journey of a bot, part of its state
    struct TravelState
    {
        TravelStage stage = TravelStage::None;
        bool isWayClosed = false;           // the walk to walkTarget was given up, see BotWalk
        bool walkOnly = false;              // a flight did not work: this journey goes on foot
        bool noLearning = false;            // ... and it does not look for new flight masters
        bool noHearth = false;              // the hearthstone did not work
        uint8_t tries = 0;
        uint16_t nodeFrom = 0;              // flight: indexes of the nodes
        uint16_t nodeTo = 0;
        uint16_t link = 0;                  // index of the ship or portal link
        uint32_t triggerId = 0;
        uint32_t walkMap = 0;               // the map walkTarget is on
        LocationVector walkTarget;
        uint32_t expectedTime = 0;          // ms, for the way it has chosen
        uint32_t groundTime = 0;            // ... and all the way on the ground
        uint32_t learnTime = 0;             // ms since the last look for new flight masters
        uint32_t stageTime = 0;             // ms in this stage
        uint32_t waitTime = 0;              // ms at the dock
        uint32_t pollTime = 0;              // ms since the last look for the ship
        uint32_t journeyTime = 0;           // ms since the journey began
    };

    class BotTravel
    {
    public:
        /// builds the network, once (world thread, after the world database is loaded)
        void build(BotWorld const& world);

        /// One step of the journey of a bot to a place (map thread, with the decisions of the
        /// bot). elapsed: ms since the last step.
        TravelStep step(Player& bot, TravelState& travel, uint32_t teamBit, uint32_t destMap, LocationVector const& dest, TravelMeans const& means, uint32_t elapsed);

        [[nodiscard]] static std::string_view nameOf(TravelStage stage);

        [[nodiscard]] bool isActive(TravelState const& travel) const { return travel.stage != TravelStage::None; }

        [[nodiscard]] uint64_t flights() const { return m_flights.load(std::memory_order_relaxed); }
        [[nodiscard]] uint64_t learned() const { return m_learned.load(std::memory_order_relaxed); }
        [[nodiscard]] uint64_t rides() const { return m_rides.load(std::memory_order_relaxed); }
        [[nodiscard]] uint64_t portals() const { return m_portals.load(std::memory_order_relaxed); }
        [[nodiscard]] uint64_t fallbacks() const { return m_fallbacks.load(std::memory_order_relaxed); }

    private:
        struct Node
        {
            uint32_t id = 0;
            uint32_t mapId = 0;
            LocationVector pos;
            bool usable[2] = { false, false };      // by team: the side has a mount here
            bool hasMaster[2] = { false, false };   // by team: a flight master that talks to the side
            LocationVector master[2];
        };

        enum class LinkKind : uint8_t
        {
            Ship,       // boat or zeppelin
            Portal      // area trigger
        };

        struct Link
        {
            LinkKind kind = LinkKind::Ship;
            uint32_t id = 0;            // entry of the transport or id of the area trigger
            uint32_t fromMap = 0;
            LocationVector from;
            uint32_t toMap = 0;
            LocationVector to;
            uint32_t teams = 0;
            uint32_t minLevel = 0;
            uint32_t roundTrip = 0;     // ship: ms for its whole path
            uint16_t ship = 0;          // index into m_ships
        };

        struct Ship
        {
            uint32_t entry = 0;
            uint8_t deckCount = 0;
            LocationVector deck[4];     // places on the deck, relative to the ship
        };

        void buildFlights(BotWorld const& world);
        void buildShips(BotWorld const& world);
        void buildPortals(BotWorld const& world);

        TravelStep decide(Player& bot, TravelState& travel, uint32_t teamBit, uint32_t destMap, LocationVector const& dest, TravelMeans const& means);
        TravelStep approach(Player& bot, TravelState& travel, uint32_t teamBit, TravelMeans const& means, LocationVector const& target, float range, TravelStage walkStage);
        TravelStep giveUp(TravelState& travel);
        void setStage(TravelState& travel, TravelStage stage) const;

        [[nodiscard]] FlightChoice findFlight(Player& bot, TravelClock const& clock, LocationVector const& to, uint32_t team) const;
        [[nodiscard]] uint32_t flightTime(Player& bot, uint32_t team, uint16_t from, uint16_t to) const;
        bool findNewMaster(Player& bot, TravelState& travel, uint32_t team, LocationVector const& target) const;
        void queueLearning(Player& bot, uint16_t node);
        [[nodiscard]] Link const* pickLink(TravelClock const& clock, uint32_t mapId, LocationVector const& pos, uint32_t destMap, LocationVector const& dest, uint32_t teamBit, uint32_t level, bool shipsRun) const;
        [[nodiscard]] uint16_t nextNode(uint32_t team, uint16_t from, uint16_t to) const;

        void queueFlight(Player& bot, uint16_t nodeFrom, uint16_t nodeTo);
        void queueBoarding(Player& bot, Link const& link);
        void queueLeaving(Player& bot, LocationVector const& dock);

        bool m_built = false;
        std::vector<Node> m_nodes;
        std::unordered_map<uint32_t, float> m_flightLengths;    // yards of a flight path, by both nodes
        std::vector<uint16_t> m_next[2];    // by team: the next node on the way from one node to another
        std::vector<Link> m_links;
        std::vector<Ship> m_ships;

        std::atomic<uint64_t> m_flights = 0;
        std::atomic<uint64_t> m_learned = 0;    // flight masters
        std::atomic<uint64_t> m_rides = 0;
        std::atomic<uint64_t> m_portals = 0;
        std::atomic<uint64_t> m_fallbacks = 0;
    };
}
