/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <list>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

//////////////////////////////////////////////////////////////////////////////////////////
// The roads of the bots: which way leads on foot from one end of a continent to another
//
// The path finder of the core knows the ground around a unit, a few hundred yards, and only
// where the map is loaded. For a longer walk somebody has to say which pass to take.
//
// The navigation tiles of the continents are read once on a thread of their own. Of each tile
// only this is kept: the patches of ground that hang together (land, steep ground and water
// are patches of their own), and the gates, the places where one patch goes on into another.
// A long walk is a list of gates. From gate to gate the path finder of the core does the rest.
//
// Besides the ground an elevator is a gate, and so is a low kerb or a sill that the tiles do
// not join, when nothing else joins the two sides.
//
// This file knows nothing of the bots or of the maps of the server. After the tiles are read
// nothing is changed but the cache of tiles and the list of blocked steps, both behind a
// mutex: every question may be asked on any thread.
//
// A search takes some milliseconds, and now and then much longer. search() hands it to threads
// of their own, so no map waits for it. Such a search holds only numbers, no bot and no map:
// who asked may be gone when it is done. When nobody holds it any more it is not begun.

namespace Bots
{
    enum class RoadReach : uint8_t
    {
        Unknown,    ///< not read yet, no tiles of this map, or one of the places is not on the ground
        Yes,
        No
    };

    enum class RouteKind : uint8_t
    {
        Walk,       ///< walk through the gate
        Step,       ///< from `to` straight over to `exit`, without the path finder
        Ride        ///< an elevator: from `to` to `exit`
    };

    struct RouteLeg
    {
        LocationVector to;              // where to walk to
        LocationVector exit;            // where the next leg begins
        RouteKind kind = RouteKind::Walk;
        uint32_t elevator = 0;          // a ride: which one, see getElevator
    };

    struct RouteElevator
    {
        uint32_t mapId = 0;
        uint32_t entry = 0;
        LocationVector low;             // the platform at its lowest and at its highest place
        LocationVector high;
        float baseHeight = 0.0f;        // where it was put: its animation counts from there
    };

    /// A search on another thread. Everything but the first block is read only when isDone.
    struct RouteSearch
    {
        uint32_t mapId = 0;
        LocationVector from;
        LocationVector to;
        std::vector<LocationVector> avoided;

        std::vector<RouteLeg> legs;
        RoadReach reach = RoadReach::Unknown;
        uint32_t microseconds = 0;              // the search alone, without the time it waited for its turn
        std::atomic<bool> isDone = false;
    };

    class BotRoutes
    {
    public:
        BotRoutes() = default;
        ~BotRoutes();

        BotRoutes(BotRoutes&&) = delete;
        BotRoutes(BotRoutes const&) = delete;
        BotRoutes& operator=(BotRoutes&&) = delete;
        BotRoutes& operator=(BotRoutes const&) = delete;

        static BotRoutes& getInstance();

        /// Begins to read the tiles in `tileFolder` (with a slash at its end). Once, at the start.
        void start(std::string tileFolder, std::vector<uint32_t> mapIds, std::vector<RouteElevator> elevators, uint32_t searchThreads);

        /// Waits for the threads, or ends them early. Searches that were not begun are never done.
        void stop();

        [[nodiscard]] bool isReady() const { return m_isReady.load(std::memory_order_acquire); }

        /// The way from one place to another, without its two ends. Empty and Yes: both on the
        /// same patch. A place on loose ground (a tent, a cart) is reached from the ground beside it.
        /// `avoided`: places that are only passed when everything else is much longer.
        RoadReach find(uint32_t mapId, LocationVector const& from, LocationVector const& to, std::vector<RouteLeg>& legs, std::span<LocationVector const> avoided = {});

        /// The same on another thread. To give it up, let the pointer go.
        [[nodiscard]] std::shared_ptr<RouteSearch const> search(uint32_t mapId, LocationVector const& from, LocationVector const& to, std::vector<LocationVector> avoided);

        /// Something stands in a step: it is not used again in this run of the server.
        void blockStep(uint32_t mapId, LocationVector const& place);

        [[nodiscard]] RouteElevator const* getElevator(uint32_t index) const { return index < m_elevators.size() ? &m_elevators[index] : nullptr; }

        struct Summary
        {
            uint32_t maps = 0;
            uint32_t tiles = 0;
            uint32_t patches = 0;
            uint32_t gates = 0;
            uint32_t steps = 0;         // found, before the islands are left out
            uint32_t elevators = 0;     // that are used
            uint32_t milliseconds = 0;
        };

        /// What was read. Only when isReady().
        [[nodiscard]] Summary const& getSummary() const { return m_summary; }

    private:
        static constexpr uint32_t None = 0xFFFFFFFF;

        enum class Surface : uint8_t
        {
            Land,
            Steep,
            Water,
            Closed      // lava, slime, and what is no ground at all
        };

        // the axes of a tile are those of the navigation mesh: x is the y of the game, y the
        // height, z the x of the game
        struct Point
        {
            float x = 0.0f;
            float y = 0.0f;
            float z = 0.0f;
        };

        struct Face
        {
            std::array<uint16_t, 6> corners{};
            std::array<uint16_t, 6> beyond{};   // what lies behind each edge, as the tile stores it
            uint8_t count = 0;
            Surface surface = Surface::Closed;
            uint32_t patch = None;              // in this tile
        };

        struct Tile
        {
            int32_t gridX = 0;
            int32_t gridZ = 0;
            std::vector<Point> points;
            std::vector<Face> faces;
            std::vector<Surface> patches;       // the surface of each patch
        };

        struct BorderEdge
        {
            uint32_t patch = None;              // on the map
            float low = 0.0f;                   // along the border
            float high = 0.0f;
            float lowHeight = 0.0f;
            float highHeight = 0.0f;
            float across = 0.0f;                // where the border is
        };

        struct Gate
        {
            uint32_t to = None;                 // the patch behind it
            Point place;
            Point exit;
            RouteKind kind = RouteKind::Walk;
            uint32_t elevator = 0;
        };

        // A gate as it is kept: there are millions of them, and nearly all are left where they
        // are entered
        struct StoredGate
        {
            uint32_t to = None;
            Point place;
            uint32_t crossing = None;           // a step or a ride: its index in MapRoads::crossings
        };

        struct Crossing
        {
            Point exit;
            RouteKind kind = RouteKind::Step;
            uint32_t elevator = 0;
        };

        struct Patch
        {
            uint32_t firstGate = 0;
            uint32_t gateCount = 0;
            uint32_t land = 0;                  // patches with the same number are joined by gates
            uint32_t road = 0;                  // ... and by gates that no steep ground lies behind
            Surface surface = Surface::Land;
        };

        struct TileEntry
        {
            uint32_t firstPatch = 0;
            uint32_t patchCount = 0;
            uint8_t fileX = 0;
            uint8_t fileY = 0;
        };

        struct MapRoads
        {
            Point origin;
            float tileWidth = 0.0f;
            float tileHeight = 0.0f;
            std::unordered_map<uint64_t, TileEntry> tiles;  // by their place in the grid
            std::vector<Patch> patches;
            std::vector<StoredGate> gates;
            std::vector<Crossing> crossings;
        };

        using TilePointer = std::shared_ptr<Tile const>;
        using FoundGate = std::pair<uint32_t, Gate>;        // the patch in front of it, and the gate

        void readAll();
        void searchAll();
        bool readMap(uint32_t mapId, std::vector<std::pair<uint8_t, uint8_t>> const& files, MapRoads& roads);
        [[nodiscard]] TilePointer readTile(uint32_t mapId, uint8_t fileX, uint8_t fileY) const;
        static void splitIntoPatches(Tile& tile);

        static void findInnerGates(Tile const& tile, uint32_t firstPatch, std::vector<FoundGate>& found);
        static void findBorderEdges(Tile const& tile, uint32_t firstPatch, std::array<std::vector<BorderEdge>, 4>& sides);
        static void findBorderGates(std::vector<BorderEdge> const& mine, std::vector<BorderEdge> const& theirs, bool isAlongZ, std::vector<FoundGate>& found);
        static void findSteps(Tile const& tile, uint32_t firstPatch, std::vector<FoundGate>& found);

        [[nodiscard]] TilePointer getTile(uint32_t mapId, TileEntry const& entry);
        [[nodiscard]] MapRoads const* getRoads(uint32_t mapId) const;
        [[nodiscard]] static std::vector<float> measurePatches(Tile const& tile);
        [[nodiscard]] static TileEntry const* findTile(MapRoads const& roads, Point const& point);
        [[nodiscard]] uint32_t locate(uint32_t mapId, MapRoads const& roads, LocationVector const& place);
        [[nodiscard]] uint32_t locateBeside(uint32_t mapId, MapRoads const& roads, LocationVector const& place, Point& landing, uint32_t land = None);
        [[nodiscard]] bool isBlocked(uint32_t mapId, Point const& place);

        std::string m_folder;
        std::vector<uint32_t> m_mapIds;
        std::vector<RouteElevator> m_elevators;
        std::unordered_map<uint32_t, MapRoads> m_roads;
        Summary m_summary;

        std::thread m_reader;
        std::atomic<bool> m_isReady = false;
        std::atomic<bool> m_isStopped = false;

        std::vector<std::thread> m_searchers;
        std::mutex m_searchMutex;                           // m_searches. Leaf.
        std::condition_variable m_searchAdded;
        std::deque<std::shared_ptr<RouteSearch>> m_searches;

        std::mutex m_cacheMutex;                            // m_cache, m_cacheIndex. Leaf.
        std::list<std::pair<uint64_t, TilePointer>> m_cache;    // the one used last first
        std::unordered_map<uint64_t, std::list<std::pair<uint64_t, TilePointer>>::iterator> m_cacheIndex;

        std::mutex m_blockedMutex;                          // m_blocked. Leaf.
        std::unordered_set<uint64_t> m_blocked;
    };
}

#define sBotRoutes Bots::BotRoutes::getInstance()
