/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotTravel.hpp"
#include "BotWorld.hpp"

#include "Logging/Logger.hpp"
#include "Management/ObjectMgr.hpp"
#include "Management/TaxiMgr.hpp"
#include "Management/TransporterHandler.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Transporter.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Spell/Definitions/AuraEffects.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/MySQLStructures.h"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Random.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <queue>
#include <unordered_map>
#include <utility>

namespace Bots
{
    namespace
    {
        constexpr uint32_t Continents[] = { 0, 1, 530, 571 };
        constexpr size_t ContinentCount = sizeof(Continents) / sizeof(Continents[0]);

        constexpr uint16_t NoNode = 0xFFFF;
        constexpr uint8_t NoWay = 0xFF;

        // more flight nodes on the continents than any client has: the table of the ways would not pay
        constexpr size_t MaxNodes = 2000;
        constexpr uint32_t MaxHops = 64;

        constexpr float ArriveRange = 40.0f;        // yards to the place at which the journey is over
        constexpr float MasterNodeRange = 150.0f;   // a flight master stands this near to its node
        constexpr float TalkRange = 10.0f;          // yards to the flight master to talk to it
        constexpr float MasterSearchRange = 25.0f;
        constexpr float DockRange = 45.0f;          // a bot waits this near to where the ship stops
        constexpr float DockedRange = 15.0f;        // the ship lies at its stop
        constexpr float PortalRange = 9.0f;
        constexpr float DockTownRange = 500.0f;     // a town this near decides who may use a dock
        constexpr float RoadFactor = 1.25f;         // a way on the ground is that much longer than the line
        constexpr float FlightSpeed = 32.0f;        // yards a second, as the core flies a player
        constexpr uint32_t FlightTalkTime = 5000;   // ms at the flight master, and to get going after it
        constexpr uint32_t FlightMinGain = 20000;   // ms a flight has to save: it costs money
        constexpr size_t NearMasters = 3;           // flight masters around the bot that are looked at
        constexpr size_t NearNodes = 8;             // ... and nodes around the place
        constexpr float LearnRange = 300.0f;        // yards to a flight master it does not know
        constexpr float LearnDetour = 120.0f;       // yards it goes out of its way for it
        constexpr uint32_t LearnPause = 10000;      // ms between two looks for one
        constexpr uint32_t HearthTime = 12000;      // ms for the hearthstone
        constexpr uint32_t HearthMinGain = 180000;  // ms it has to save: it is not ready again for long

        constexpr uint32_t JourneyLimit = 40 * 60 * 1000;   // ms after which a journey is given up
        constexpr uint32_t WalkLimit = 15 * 60 * 1000;      // ms on foot to a flight master, a dock or a portal
        constexpr uint32_t LearnLimit = 3 * 60 * 1000;      // ms to a flight master on the way
        constexpr uint32_t AnswerTime = 4000;               // ms the thread of the map has to do what was asked
        constexpr uint32_t ShipPollTime = 1000;
        constexpr uint8_t MaxTries = 3;

        float distance2d(LocationVector const& left, LocationVector const& right)
        {
            const float dx = left.x - right.x;
            const float dy = left.y - right.y;
            return std::sqrt(dx * dx + dy * dy);
        }

        size_t continentIndex(uint32_t mapId)
        {
            for (size_t i = 0; i < ContinentCount; ++i)
            {
                if (Continents[i] == mapId)
                    return i;
            }

            return ContinentCount;
        }

        uint32_t teamOf(uint32_t teamBit)
        {
            return teamBit == TeamBitAlliance ? static_cast<uint32_t>(TEAM_ALLIANCE) : static_cast<uint32_t>(TEAM_HORDE);
        }

        bool isInTaxiMask(TaxiMask const& mask, uint32_t nodeId)
        {
            if (nodeId == 0 || (nodeId - 1) / 8 >= mask.size())
                return false;

            return (mask[(nodeId - 1) / 8] & static_cast<uint8_t>(1u << ((nodeId - 1) % 8))) != 0;
        }

        // the living flight master next to a player
        Creature* findMaster(WorldMap& map, Player& player)
        {
            std::vector<Creature*> around;
            map.getSpatialIndex().collectObjectsInRange<Creature>(player.GetPosition(), MasterSearchRange, around);

            for (Creature* creature : around)
            {
                if (creature != nullptr && creature->IsInWorld() && creature->isAlive() && creature->isTaxi() && !creature->isHostileTo(&player))
                    return creature;
            }

            return nullptr;
        }

        // A player has to have been at a node to fly to it.
        bool knowsNode(Player& player, uint32_t nodeId)
        {
            TaxiPath const* taxi = player.getTaxiData();
            return (!worldConfig.bots.knownFlightsOnly && !worldConfig.bots.earnedProgress) || (taxi != nullptr && taxi->isTaximaskNodeKnown(nodeId));
        }

        // Dry ground next to the stop of a ship: the pier or the platform of the tower. Looked for
        // in rings around the stop, the nearest one at about the height of the stop wins.
        LocationVector findLanding(WorldMap& map, LocationVector const& dock)
        {
            LocationVector other = dock;
            bool hasOther = false;

            for (float radius = 10.0f; radius <= 80.0f; radius += 10.0f)
            {
                for (uint32_t step = 0; step < 12; ++step)
                {
                    const float angle = static_cast<float>(step) * 0.5235988f;
                    const float x = dock.x + std::cos(angle) * radius;
                    const float y = dock.y + std::sin(angle) * radius;

                    const float ground = map.getHeight(LocationVector(x, y, dock.z + 15.0f, 0.0f), true, 80.0f);
                    if (ground < -5000.0f)
                        continue;

                    const float water = map.getWaterLevel(x, y);
                    if (water > -5000.0f && ground < water + 0.3f)
                        continue;

                    const LocationVector spot(x, y, ground + 0.5f, angle);
                    if (std::fabs(ground - dock.z) <= 12.0f)
                        return spot;

                    if (!hasOther)
                    {
                        hasOther = true;
                        other = spot;
                    }
                }
            }

            // no dry ground at all: it gets off where the ship lies and swims
            return other;
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // World thread, once: the network

    void BotTravel::build(BotWorld const& world)
    {
        if (m_built)
            return;

        m_built = true;

        buildFlights(world);
        buildShips(world);
        buildPortals(world);

        size_t masters = 0;
        for (Node const& node : m_nodes)
            masters += (node.hasMaster[0] || node.hasMaster[1]) ? 1 : 0;

        size_t ships = 0;
        for (Link const& link : m_links)
            ships += link.kind == LinkKind::Ship ? 1 : 0;

        sLogger.info("TestBots : travel network has {} flight nodes ({} with a flight master), {} ship links, {} portal links",
            m_nodes.size(), masters, ships, m_links.size() - ships);
    }

    void BotTravel::buildFlights(BotWorld const& world)
    {
        std::unordered_map<uint32_t, uint16_t> indexOf;

        for (auto const& [nodeId, entry] : sTaxiNodesStore)
        {
            if (continentIndex(entry.mapId) == ContinentCount || !isInTaxiMask(sTaxiNodesMask, nodeId))
                continue;

            Node node;
            node.id = nodeId;
            node.mapId = entry.mapId;
            node.pos = LocationVector(entry.x, entry.y, entry.z, 0.0f);
            node.usable[TEAM_ALLIANCE] = entry.mountCreatureId[1] != 0;
            node.usable[TEAM_HORDE] = entry.mountCreatureId[0] != 0;
            if (!node.usable[0] && !node.usable[1])
                continue;

            if (m_nodes.size() >= MaxNodes)
            {
                sLogger.warning("TestBots : more than {} flight nodes on the continents, the bots do not fly", MaxNodes);
                m_nodes.clear();
                return;
            }

            indexOf[nodeId] = static_cast<uint16_t>(m_nodes.size());
            m_nodes.push_back(node);
        }

        // The flight master of a node, found the way the core finds the node of a flight master.
        for (FlightMasterSpot const& master : world.flightMasters())
        {
            for (const uint32_t teamBit : { TeamBitAlliance, TeamBitHorde })
            {
                if ((master.teams & teamBit) == 0)
                    continue;

                const uint32_t team = teamOf(teamBit);
                const uint32_t nodeId = sTaxiMgr.getNearestTaxiNode(master.pos, master.mapId, team);
                const auto itr = indexOf.find(nodeId);
                if (itr == indexOf.end())
                    continue;

                Node& node = m_nodes[itr->second];
                if (!node.usable[team] || node.hasMaster[team] || distance2d(node.pos, master.pos) > MasterNodeRange)
                    continue;

                node.hasMaster[team] = true;
                node.master[team] = master.pos;
            }
        }

        // The flight paths between two nodes of one continent. A path that leaves the map needs
        // a client to get on, those are left out.
        struct Edge
        {
            uint16_t to;
            float length;
        };

        const size_t count = m_nodes.size();
        std::vector<std::vector<Edge>> edges(count);

        for (auto const& [sourceId, destinations] : sTaxiPathSetBySource)
        {
            const auto sourceItr = indexOf.find(sourceId);
            if (sourceItr == indexOf.end())
                continue;

            Node const& source = m_nodes[sourceItr->second];

            for (auto const& [destinationId, path] : destinations)
            {
                const auto destinationItr = indexOf.find(destinationId);
                if (destinationItr == indexOf.end() || destinationItr->second == sourceItr->second)
                    continue;

                Node const& destination = m_nodes[destinationItr->second];
                if (destination.mapId != source.mapId || path.ID == 0 || path.ID >= sTaxiPathNodesByPath.size())
                    continue;

                TaxiPathNodeList const& points = sTaxiPathNodesByPath[path.ID];
                if (points.size() < 2)
                    continue;

                const uint32_t mapId = source.mapId;
                if (!std::all_of(points.begin(), points.end(), [mapId](WDB::Structures::TaxiPathNodeEntry const* point) { return point != nullptr && point->mapId == mapId; }))
                    continue;

                float length = 0.0f;
                for (size_t i = 1; i < points.size(); ++i)
                    length += LocationVector(points[i - 1]->x, points[i - 1]->y, points[i - 1]->z, 0.0f).getExactDist(LocationVector(points[i]->x, points[i]->y, points[i]->z, 0.0f));

                edges[sourceItr->second].push_back({ destinationItr->second, std::max(1.0f, length) });
                m_flightLengths[static_cast<uint32_t>(sourceItr->second) << 16 | destinationItr->second] = length;
            }
        }

        // the shortest way from every node to every other one, by team
        using Reached = std::pair<float, uint16_t>;
        std::vector<float> lengths(count);
        std::vector<uint16_t> before(count);

        for (uint32_t team = 0; team < 2; ++team)
        {
            std::vector<uint16_t>& next = m_next[team];
            next.assign(count * count, NoNode);

            for (size_t start = 0; start < count; ++start)
            {
                if (!m_nodes[start].usable[team])
                    continue;

                std::fill(lengths.begin(), lengths.end(), std::numeric_limits<float>::max());
                std::fill(before.begin(), before.end(), NoNode);
                lengths[start] = 0.0f;

                std::priority_queue<Reached, std::vector<Reached>, std::greater<Reached>> open;
                open.push({ 0.0f, static_cast<uint16_t>(start) });

                while (!open.empty())
                {
                    const Reached reached = open.top();
                    open.pop();

                    if (reached.first > lengths[reached.second])
                        continue;

                    for (Edge const& edge : edges[reached.second])
                    {
                        if (!m_nodes[edge.to].usable[team])
                            continue;

                        const float length = reached.first + edge.length;
                        if (length < lengths[edge.to])
                        {
                            lengths[edge.to] = length;
                            before[edge.to] = reached.second;
                            open.push({ length, edge.to });
                        }
                    }
                }

                // the first node after the start on the way to every node that was reached
                for (size_t end = 0; end < count; ++end)
                {
                    if (end == start || before[end] == NoNode)
                        continue;

                    uint16_t first = static_cast<uint16_t>(end);
                    while (before[first] != start)
                        first = before[first];

                    next[start * count + end] = first;
                }
            }
        }
    }

    void BotTravel::buildShips(BotWorld const& world)
    {
        struct Stop
        {
            uint32_t mapId;
            LocationVector pos;
        };

        for (auto const& spawned : sMySQLStore._transportDataStore)
        {
            const uint32_t entry = spawned.first;

            TransportTemplate const* transport = sTransportHandler.getTransportTemplate(entry);
            GameObjectProperties const* properties = sMySQLStore.getGameObjectProperties(entry);
            if (transport == nullptr || properties == nullptr || transport->inInstance || transport->mapsUsed.size() < 2)
                continue;

            // where it waits: the stops of its path on the continents
            std::vector<Stop> stops;
            for (KeyFrame const& frame : transport->keyFrames)
            {
                if (!frame.isStopFrame() || continentIndex(frame.Node.mapid) == ContinentCount)
                    continue;

                const LocationVector pos(frame.Node.x, frame.Node.y, frame.Node.z, 0.0f);
                const bool known = std::any_of(stops.begin(), stops.end(), [&frame, &pos](Stop const& stop) { return stop.mapId == frame.Node.mapid && distance2d(stop.pos, pos) < DockedRange; });
                if (!known)
                    stops.push_back({ frame.Node.mapid, pos });
            }

            if (stops.size() < 2 || m_ships.size() >= NoNode)
                continue;

            // Where a passenger stands: the places of the crew, which are on the deck. They are
            // stored relative to the ship, on the map that the ship names for its passengers.
            Ship ship;
            ship.entry = entry;

            const uint32_t crewMap = properties->mo_transport.map_id;
            if (crewMap != 0 && crewMap < sMySQLStore._creatureSpawnsStore.size())
            {
                for (const auto* spawn : sMySQLStore._creatureSpawnsStore[crewMap])
                {
                    if (ship.deckCount >= sizeof(ship.deck) / sizeof(ship.deck[0]))
                        break;

                    if (spawn == nullptr)
                        continue;

                    ship.deck[ship.deckCount] = spawn->spawnPoint;
                    ++ship.deckCount;
                }
            }

            const uint16_t shipIndex = static_cast<uint16_t>(m_ships.size());
            bool used = false;

            for (Stop const& from : stops)
            {
                for (Stop const& to : stops)
                {
                    if (from.mapId == to.mapId)
                        continue;

                    Link link;
                    link.kind = LinkKind::Ship;
                    link.id = entry;
                    link.fromMap = from.mapId;
                    link.from = from.pos;
                    link.toMap = to.mapId;
                    link.to = to.pos;
                    // a dock in or next to a town of one side is not for the other side
                    link.teams = world.teamsAround(from.mapId, from.pos, DockTownRange) & world.teamsAround(to.mapId, to.pos, DockTownRange);
                    link.roundTrip = transport->pathTime;
                    link.ship = shipIndex;

                    if (link.teams != 0 && m_links.size() < NoNode)
                    {
                        m_links.push_back(link);
                        used = true;
                    }
                }
            }

            if (used)
                m_ships.push_back(ship);
        }
    }

    void BotTravel::buildPortals(BotWorld const& world)
    {
        // an area trigger on one continent that brings a player to another one
        for (auto const& [triggerId, trigger] : *sMySQLStore.getAreaTriggersStore())
        {
            if (trigger.type != ATTYPE_TELEPORT || continentIndex(trigger.mapId) == ContinentCount)
                continue;

            const auto* area = sAreaTriggerStore.lookupEntry(triggerId);
            if (area == nullptr || area->mapId == trigger.mapId || continentIndex(area->mapId) == ContinentCount)
                continue;

            Link link;
            link.kind = LinkKind::Portal;
            link.id = triggerId;
            link.fromMap = area->mapId;
            link.from = LocationVector(area->x, area->y, area->z, 0.0f);
            link.toMap = trigger.mapId;
            link.to = LocationVector(trigger.x, trigger.y, trigger.z, trigger.o);
            link.teams = world.teamsAround(link.fromMap, link.from, DockTownRange);
            link.minLevel = trigger.requiredLevel;

            if (link.teams != 0 && m_links.size() < NoNode)
                m_links.push_back(link);
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Map thread: questions to the network

    uint16_t BotTravel::nextNode(uint32_t team, uint16_t from, uint16_t to) const
    {
        const size_t count = m_nodes.size();
        if (team > 1 || from >= count || to >= count || m_next[team].size() != count * count)
            return NoNode;

        return m_next[team][static_cast<size_t>(from) * count + to];
    }

    // ms in the air, NoFlight: there is none, the bot does not know a node of it or cannot pay
    uint32_t BotTravel::flightTime(Player& bot, uint32_t team, uint16_t from, uint16_t to) const
    {
        uint64_t fare = 0;
        float length = 0.0f;
        uint16_t current = from;
        for (uint32_t hops = 0; current != to; ++hops)
        {
            const uint16_t next = nextNode(team, current, to);
            if (next == NoNode || hops >= MaxHops || !knowsNode(bot, m_nodes[next].id))
                return NoFlight;

            uint32_t path = 0;
            uint32_t cost = 0;
            sTaxiMgr.getTaxiPath(m_nodes[current].id, m_nodes[next].id, path, cost);
            const auto flight = m_flightLengths.find(static_cast<uint32_t>(current) << 16 | next);
            if (path == 0 || flight == m_flightLengths.end())
                return NoFlight;

            fare += cost;
            length += flight->second;
            current = next;
        }

        return bot.getCoinage() >= fare ? static_cast<uint32_t>(length / FlightSpeed * 1000.0f) : NoFlight;
    }

    FlightChoice BotTravel::findFlight(Player& bot, TravelClock const& clock, LocationVector const& to, uint32_t team) const
    {
        const uint32_t mapId = bot.GetMapId();
        const LocationVector from = bot.GetPosition();

        // (the node of the flight master it starts at is learned there)
        std::vector<FlightStop> starts;
        std::vector<FlightStop> ends;
        for (size_t i = 0; team <= 1 && i < m_nodes.size(); ++i)
        {
            Node const& node = m_nodes[i];
            if (node.mapId != mapId)
                continue;

            if (node.hasMaster[team])
                starts.push_back({ static_cast<uint16_t>(i), distance2d(node.master[team], from) * RoadFactor });
            if (node.usable[team] && knowsNode(bot, node.id))
                ends.push_back({ static_cast<uint16_t>(i), distance2d(node.pos, to) * RoadFactor });
        }

        const auto keepNearest = [](std::vector<FlightStop>& stops, size_t count)
        {
            const size_t kept = std::min(count, stops.size());
            std::partial_sort(stops.begin(), stops.begin() + static_cast<std::ptrdiff_t>(kept), stops.end(), [](FlightStop const& left, FlightStop const& right) { return left.distance < right.distance; });
            stops.resize(kept);
        };
        keepNearest(starts, NearMasters);
        keepNearest(ends, NearNodes);

        TravelClock flightClock = clock;
        flightClock.minGain = std::max(clock.minGain, FlightMinGain);
        return chooseFlight(flightClock, distance2d(from, to) * RoadFactor, starts, ends, FlightTalkTime, [&](uint16_t start, uint16_t end) { return flightTime(bot, team, start, end); });
    }

    // A flight master near its way whose node it does not know: there first.
    bool BotTravel::findNewMaster(Player& bot, TravelState& travel, uint32_t team, LocationVector const& target) const
    {
        if ((!worldConfig.bots.knownFlightsOnly && !worldConfig.bots.earnedProgress) || team > 1)
            return false;

        const LocationVector own = bot.GetPosition();
        const float direct = distance2d(own, target);

        size_t best = NoNode;
        float bestDistance = LearnRange;
        for (size_t i = 0; i < m_nodes.size(); ++i)
        {
            Node const& node = m_nodes[i];
            if (node.mapId != bot.GetMapId() || !node.hasMaster[team] || knowsNode(bot, node.id))
                continue;

            const float distance = distance2d(own, node.master[team]);
            if (distance < bestDistance && distance + distance2d(node.master[team], target) - direct <= LearnDetour)
            {
                bestDistance = distance;
                best = i;
            }
        }

        if (best == NoNode)
            return false;

        travel.nodeFrom = static_cast<uint16_t>(best);
        travel.walkTarget = m_nodes[best].master[team];
        setStage(travel, TravelStage::WalkToLearn);
        return true;
    }

    BotTravel::Link const* BotTravel::pickLink(TravelClock const& clock, uint32_t mapId, LocationVector const& pos, uint32_t destMap, LocationVector const& dest, uint32_t teamBit, uint32_t level, bool shipsRun) const
    {
        const size_t fromIndex = continentIndex(mapId);
        const size_t destIndex = continentIndex(destMap);
        if (fromIndex == ContinentCount || destIndex == ContinentCount)
            return nullptr;

        const auto isOpen = [teamBit, level](Link const& link) { return (link.teams & teamBit) != 0 && level >= link.minLevel; };

        // how many links every continent is away from the one of the place
        uint8_t hops[ContinentCount];
        std::fill(std::begin(hops), std::end(hops), NoWay);
        hops[destIndex] = 0;

        for (size_t round = 0; round < ContinentCount; ++round)
        {
            for (Link const& link : m_links)
            {
                if (!isOpen(link))
                    continue;

                const size_t from = continentIndex(link.fromMap);
                const size_t to = continentIndex(link.toMap);
                if (hops[to] != NoWay && hops[to] + 1 < hops[from])
                    hops[from] = static_cast<uint8_t>(hops[to] + 1);
            }
        }

        if (hops[fromIndex] == NoWay || hops[fromIndex] == 0)
            return nullptr;

        // of the links that bring it one continent nearer: the one that takes the
        // least time. A ship is waited for half of its round, and takes the other half.
        Link const* best = nullptr;
        uint64_t bestTime = std::numeric_limits<uint64_t>::max();
        for (Link const& link : m_links)
        {
            if (link.fromMap != mapId || !isOpen(link) || (!shipsRun && link.kind == LinkKind::Ship))
                continue;

            if (hops[continentIndex(link.toMap)] + 1 != hops[fromIndex])
                continue;

            uint64_t time = static_cast<uint64_t>(clock.travelTime(distance2d(pos, link.from) * RoadFactor)) + (link.kind == LinkKind::Ship ? link.roundTrip : 0);
            if (link.toMap == destMap)
                time += clock.travelTime(distance2d(link.to, dest) * RoadFactor);

            if (time < bestTime)
            {
                bestTime = time;
                best = &link;
            }
        }

        return best;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Map thread: the journey of a bot

    std::string_view BotTravel::nameOf(TravelStage stage)
    {
        switch (stage)
        {
            case TravelStage::WalkToDest:
                return "on the last stretch";
            case TravelStage::WalkToMaster:
                return "on the way to a flight master";
            case TravelStage::AskFlight:
                return "asks for a flight";
            case TravelStage::Flying:
                return "flies";
            case TravelStage::WalkToDock:
                return "on the way to a dock";
            case TravelStage::WaitShip:
                return "waits for its ship";
            case TravelStage::Boarding:
                return "goes on board";
            case TravelStage::Riding:
                return "on a ship";
            case TravelStage::Leaving:
                return "leaves the ship";
            case TravelStage::WalkToLearn:
                return "on the way to a flight master it does not know";
            case TravelStage::AskLearn:
                return "talks to a flight master";
            case TravelStage::AskHearth:
                return "uses its hearthstone";
            case TravelStage::WalkToPortal:
                return "on the way to a portal";
            case TravelStage::AskPortal:
                return "walks into a portal";
            default:
                return "decides";
        }
    }

    void BotTravel::setStage(TravelState& travel, TravelStage stage) const
    {
        travel.stage = stage;
        travel.stageTime = 0;
        travel.pollTime = 0;
    }

    TravelStep BotTravel::giveUp(TravelState& travel)
    {
        travel = TravelState{};

        if (!worldConfig.bots.teleportFallback)
            return TravelStep::Stuck;

        m_fallbacks.fetch_add(1, std::memory_order_relaxed);
        return TravelStep::Teleport;
    }

    TravelStep BotTravel::approach(Player& bot, TravelState& travel, uint32_t teamBit, TravelMeans const& means, LocationVector const& target, float range, TravelStage walkStage)
    {
        const uint32_t mapId = bot.GetMapId();
        const LocationVector own = bot.GetPosition();

        travel.walkMap = mapId;

        // a long way: what gets it there soonest from door to door
        const float distance = distance2d(own, target);
        travel.groundTime = means.clock.travelTime(distance * RoadFactor);
        travel.expectedTime = travel.groundTime;
        if (distance > std::max(worldConfig.bots.walkRange, range))
        {
            const uint32_t team = teamOf(teamBit);
            FlightChoice flight;
            if (!travel.walkOnly)
                flight = findFlight(bot, means.clock, target, team);

            if (flight.isFaster)
                travel.expectedTime = flight.time;

            if (means.canHearth && !travel.noHearth)
            {
                const uint32_t hearthTime = HearthTime + means.clock.travelTime(distance2d(means.hearthPlace, target) * RoadFactor);
                if (hearthTime + HearthMinGain < travel.expectedTime)
                {
                    travel.expectedTime = hearthTime;
                    setStage(travel, TravelStage::AskHearth);
                    return TravelStep::Hearth;
                }
            }

            if (flight.isFaster)
            {
                travel.nodeFrom = flight.from;
                travel.nodeTo = flight.to;
                travel.tries = 0;
                travel.walkTarget = m_nodes[flight.from].master[team];
                setStage(travel, TravelStage::WalkToMaster);
                return TravelStep::Walk;
            }
        }

        travel.walkTarget = target;
        setStage(travel, walkStage);
        return TravelStep::Walk;
    }

    TravelStep BotTravel::decide(Player& bot, TravelState& travel, uint32_t teamBit, uint32_t destMap, LocationVector const& dest, TravelMeans const& means)
    {
        // it is carried already: a flight that went on after a login, a ship it did not leave
        if (bot.isOnTaxi() || bot.isInFlight())
        {
            setStage(travel, TravelStage::Flying);
            return TravelStep::Busy;
        }

        if (bot.GetTransport() != nullptr)
        {
            queueLeaving(bot, bot.GetPosition());
            setStage(travel, TravelStage::Leaving);
            return TravelStep::Busy;
        }

        const uint32_t mapId = bot.GetMapId();
        const LocationVector own = bot.GetPosition();

        if (mapId == destMap)
        {
            if (distance2d(own, dest) < ArriveRange)
            {
                travel = TravelState{};
                return TravelStep::Arrived;
            }

            return approach(bot, travel, teamBit, means, dest, ArriveRange, TravelStage::WalkToDest);
        }

        // Another continent: the boat, zeppelin or portal that brings it nearer. A ship between
        // two continents only runs on the continent itself, not on its layers.
        WorldMap* map = bot.getWorldMap();
        const bool shipsRun = map != nullptr && !map->isLayer();

        Link const* link = pickLink(means.clock, mapId, own, destMap, dest, teamBit, bot.getLevel(), shipsRun);
        if (link == nullptr)
            return giveUp(travel);

        travel.link = static_cast<uint16_t>(link - m_links.data());
        travel.waitTime = 0;
        travel.tries = 0;

        if (link->kind == LinkKind::Ship)
            return approach(bot, travel, teamBit, means, link->from, DockRange, TravelStage::WalkToDock);

        return approach(bot, travel, teamBit, means, link->from, PortalRange, TravelStage::WalkToPortal);
    }

    TravelStep BotTravel::step(Player& bot, TravelState& travel, uint32_t teamBit, uint32_t destMap, LocationVector const& dest, TravelMeans const& means, uint32_t elapsed)
    {
        if (!m_built)
            return giveUp(travel);

        travel.stageTime += elapsed;
        travel.journeyTime += elapsed;

        // A flight ends by itself, it is never broken off. Everything else is given up when the
        // journey takes too long.
        const bool flying = bot.isOnTaxi() || bot.isInFlight();
        if (travel.journeyTime > JourneyLimit && !flying && (worldConfig.bots.teleportFallback || bot.GetTransport() == nullptr))
            return giveUp(travel);

        // No way on foot to where it wanted to go. Without the flight master it goes all the way
        // on foot, for everything else there is no other way.
        if (travel.isWayClosed)
        {
            travel.isWayClosed = false;
            if (travel.stage != TravelStage::WalkToMaster && travel.stage != TravelStage::WalkToLearn)
                return giveUp(travel);

            (travel.stage == TravelStage::WalkToMaster ? travel.walkOnly : travel.noLearning) = true;
            setStage(travel, TravelStage::None);
            return TravelStep::Busy;
        }

        Link const* link = travel.link < m_links.size() ? &m_links[travel.link] : nullptr;
        const LocationVector own = bot.GetPosition();

        // on foot past a flight master it does not know
        const bool isWalking = travel.stage == TravelStage::WalkToDest || travel.stage == TravelStage::WalkToMaster || travel.stage == TravelStage::WalkToDock || travel.stage == TravelStage::WalkToPortal;
        if (isWalking && !travel.noLearning && bot.GetMapId() == travel.walkMap)
        {
            travel.learnTime += elapsed;
            if (travel.learnTime >= LearnPause)
            {
                travel.learnTime = 0;
                if (findNewMaster(bot, travel, teamOf(teamBit), travel.walkTarget))
                    return TravelStep::Walk;
            }
        }

        switch (travel.stage)
        {
            case TravelStage::None:
                return decide(bot, travel, teamBit, destMap, dest, means);

            case TravelStage::WalkToDest:
            {
                if (bot.GetMapId() != destMap || bot.GetMapId() != travel.walkMap)
                {
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                if (distance2d(own, dest) < ArriveRange)
                {
                    travel = TravelState{};
                    return TravelStep::Arrived;
                }

                travel.walkTarget = dest;
                return TravelStep::Walk;
            }

            case TravelStage::WalkToLearn:
            {
                if (bot.GetMapId() != travel.walkMap || travel.nodeFrom >= m_nodes.size())
                {
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                if (distance2d(own, travel.walkTarget) < TalkRange)
                {
                    queueLearning(bot, travel.nodeFrom);
                    setStage(travel, TravelStage::AskLearn);
                    return TravelStep::Busy;
                }

                if (travel.stageTime > LearnLimit)
                {
                    travel.noLearning = true;
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                return TravelStep::Walk;
            }

            case TravelStage::AskLearn:
            {
                const bool isKnown = travel.nodeFrom < m_nodes.size() && knowsNode(bot, m_nodes[travel.nodeFrom].id);
                if (!isKnown && travel.stageTime <= AnswerTime)
                    return TravelStep::Busy;

                // (nobody there: it does not come back for it)
                if (!isKnown)
                    travel.noLearning = true;

                setStage(travel, TravelStage::None);
                return TravelStep::Busy;
            }

            case TravelStage::AskHearth:
            {
                // (the teleport comes a moment after the cast)
                if (bot.isCastingSpell() || travel.stageTime <= AnswerTime)
                    return TravelStep::Busy;

                travel.noHearth = true;
                setStage(travel, TravelStage::None);
                return TravelStep::Busy;
            }

            case TravelStage::WalkToMaster:
            {
                if (bot.GetMapId() != travel.walkMap)
                {
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                if (distance2d(own, travel.walkTarget) < TalkRange)
                {
                    queueFlight(bot, travel.nodeFrom, travel.nodeTo);
                    setStage(travel, TravelStage::AskFlight);
                    return TravelStep::Busy;
                }

                // the flight master is not reached: the rest of the journey goes on foot
                if (travel.stageTime > WalkLimit)
                {
                    travel.walkOnly = true;
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                return TravelStep::Walk;
            }

            case TravelStage::AskFlight:
            {
                if (flying)
                {
                    setStage(travel, TravelStage::Flying);
                    return TravelStep::Busy;
                }

                if (travel.stageTime > AnswerTime)
                {
                    // in a fight, no money any more, the flight master is gone: again, then on foot
                    if (++travel.tries >= MaxTries)
                    {
                        travel.walkOnly = true;
                        setStage(travel, TravelStage::None);
                    }
                    else
                    {
                        queueFlight(bot, travel.nodeFrom, travel.nodeTo);
                        travel.stageTime = 0;
                    }
                }

                return TravelStep::Busy;
            }

            case TravelStage::Flying:
            {
                // landed: how it goes on is decided from where it stands now
                if (!flying)
                    setStage(travel, TravelStage::None);

                return TravelStep::Busy;
            }

            case TravelStage::WalkToDock:
            case TravelStage::WalkToPortal:
            {
                if (link == nullptr || bot.GetMapId() != link->fromMap || bot.GetMapId() != travel.walkMap)
                {
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                if (travel.stageTime > WalkLimit)
                    return giveUp(travel);

                const bool toDock = travel.stage == TravelStage::WalkToDock;
                if (distance2d(own, link->from) >= (toDock ? DockRange : PortalRange))
                {
                    travel.walkTarget = link->from;
                    return TravelStep::Walk;
                }

                if (toDock)
                {
                    setStage(travel, TravelStage::WaitShip);
                    return TravelStep::Busy;
                }

                travel.triggerId = link->id;
                setStage(travel, TravelStage::AskPortal);
                return TravelStep::Portal;
            }

            case TravelStage::WaitShip:
            {
                if (link == nullptr || link->kind != LinkKind::Ship || bot.GetMapId() != link->fromMap)
                {
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                travel.waitTime += elapsed;
                if (travel.waitTime > worldConfig.bots.transportWaitSeconds * 1000)
                    return giveUp(travel);

                travel.pollTime += elapsed;
                if (travel.pollTime < ShipPollTime || !bot.movespline->Finalized())
                    return TravelStep::Busy;

                travel.pollTime = 0;

                // A first look, the thread of the map looks again before the bot steps on.
                Transporter* ship = sTransportHandler.getTransporterByEntry(link->id);
                if (ship != nullptr && ship->IsInWorld() && ship->getWorldMap() == bot.getWorldMap() && distance2d(ship->GetPosition(), link->from) < DockedRange)
                {
                    queueBoarding(bot, *link);
                    setStage(travel, TravelStage::Boarding);
                }

                return TravelStep::Busy;
            }

            case TravelStage::Boarding:
            {
                travel.waitTime += elapsed;

                if (bot.GetTransport() != nullptr)
                    setStage(travel, TravelStage::Riding);
                else if (travel.stageTime > AnswerTime)
                    setStage(travel, TravelStage::WaitShip);

                return TravelStep::Busy;
            }

            case TravelStage::Riding:
            {
                Transporter* ship = bot.GetTransport();
                if (ship == nullptr || link == nullptr)
                {
                    // taken off the ship by something else (a teleport, a death)
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                if (bot.GetMapId() == link->toMap && ship->GetMapId() == link->toMap && distance2d(ship->GetPosition(), link->to) < DockedRange)
                {
                    queueLeaving(bot, link->to);
                    setStage(travel, TravelStage::Leaving);
                    return TravelStep::Busy;
                }

                // two rounds of the ship and it did not come by the other dock
                if (worldConfig.bots.teleportFallback && travel.stageTime > link->roundTrip * 2 + 120000)
                    return giveUp(travel);

                return TravelStep::Busy;
            }

            case TravelStage::Leaving:
            {
                if (bot.GetTransport() == nullptr)
                    setStage(travel, TravelStage::None);
                else if (travel.stageTime > AnswerTime)
                    setStage(travel, TravelStage::Riding);

                return TravelStep::Busy;
            }

            case TravelStage::AskPortal:
            {
                if (link != nullptr && bot.GetMapId() == link->toMap)
                {
                    m_portals.fetch_add(1, std::memory_order_relaxed);
                    setStage(travel, TravelStage::None);
                    return TravelStep::Busy;
                }

                if (travel.stageTime > AnswerTime * 2)
                {
                    // the portal did not take it (its level, the expansion of its account)
                    if (link == nullptr || ++travel.tries >= MaxTries)
                        return giveUp(travel);

                    setStage(travel, TravelStage::WalkToPortal);
                }

                return TravelStep::Busy;
            }

            default:
                break;
        }

        setStage(travel, TravelStage::None);
        return TravelStep::Busy;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // What changes more than the bot: done by the thread of the map before its next update

    void BotTravel::queueFlight(Player& bot, uint16_t nodeFrom, uint16_t nodeTo)
    {
        WorldMap* map = bot.getWorldMap();
        if (map == nullptr || nodeFrom >= m_nodes.size() || nodeTo >= m_nodes.size())
            return;

        const uint32_t guidLow = bot.getGuidLow();

        map->queueMapTask([this, map, guidLow, nodeFrom, nodeTo]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || !player->isAlive() || player->isInCombat())
                return;

            if (player->isOnTaxi() || player->isInFlight() || player->GetTransport() != nullptr)
                return;

            // the flight master the bot stands at
            Creature* master = findMaster(*map, *player);
            if (master == nullptr)
                return;

            // its node, as the core names it for a player that talks to this flight master
            const uint32_t team = player->GetTeam();
            const uint32_t source = sTaxiMgr.getNearestTaxiNode(master->GetPosition(), master->GetMapId(), team);
            if (source == 0 || source != m_nodes[nodeFrom].id)
                return;

            std::vector<uint32_t> nodes;
            nodes.push_back(source);

            uint16_t current = nodeFrom;
            while (current != nodeTo)
            {
                current = nextNode(team, current, nodeTo);
                if (current == NoNode || nodes.size() > MaxHops)
                    return;

                nodes.push_back(m_nodes[current].id);
            }

            // The node it stands at is learned from the flight master, the others it has to know.
            TaxiPath* taxi = player->getTaxiData();
            if (taxi == nullptr)
                return;

            if (taxi->setTaximaskNode(source))
                m_learned.fetch_add(1, std::memory_order_relaxed);

            if (!std::all_of(nodes.begin(), nodes.end(), [player](uint32_t nodeId) { return knowsNode(*player, nodeId); }))
                return;

            // (a server that lets the bots fly everywhere)
            for (const uint32_t nodeId : nodes)
                taxi->setTaximaskNode(nodeId);

            for (uint8_t i = 0; i < CURRENT_SPELL_MAX; ++i)
                player->interruptSpellWithSpellType(static_cast<CurrentSpellType>(i));

            // a flight master takes nobody in the shape of an animal
            if (player->isInDisallowedMountForm())
                player->removeAllAurasByAuraEffect(SPELL_AURA_MOD_SHAPESHIFT);

            if (player->activateTaxiPathTo(nodes, master))
                m_flights.fetch_add(1, std::memory_order_relaxed);
        });
    }

    // What the flight master does for a player that talks to it for the first time.
    void BotTravel::queueLearning(Player& bot, uint16_t node)
    {
        WorldMap* map = bot.getWorldMap();
        if (map == nullptr || node >= m_nodes.size())
            return;

        map->queueMapTask([this, map, guidLow = bot.getGuidLow(), nodeId = m_nodes[node].id]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || !player->isAlive())
                return;

            Creature* master = findMaster(*map, *player);
            if (master == nullptr || sTaxiMgr.getNearestTaxiNode(master->GetPosition(), master->GetMapId(), player->GetTeam()) != nodeId)
                return;

            if (TaxiPath* taxi = player->getTaxiData(); taxi != nullptr && taxi->setTaximaskNode(nodeId))
                m_learned.fetch_add(1, std::memory_order_relaxed);
        });
    }

    void BotTravel::queueBoarding(Player& bot, Link const& link)
    {
        WorldMap* map = bot.getWorldMap();
        if (map == nullptr || link.ship >= m_ships.size())
            return;

        const uint32_t guidLow = bot.getGuidLow();
        const uint32_t entry = link.id;
        const LocationVector dock = link.from;
        Ship const* ship = &m_ships[link.ship];

        map->queueMapTask([this, map, guidLow, entry, dock, ship]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || !player->isAlive())
                return;

            if (player->isOnTaxi() || player->GetTransport() != nullptr)
                return;

            Transporter* transporter = sTransportHandler.getTransporterByEntry(entry);
            if (transporter == nullptr || !transporter->IsInWorld() || transporter->getWorldMap() != map || distance2d(transporter->GetPosition(), dock) >= DockedRange)
                return;

            // a place on the deck, relative to the ship
            LocationVector offset(0.0f, 0.0f, 0.0f, 0.0f);
            if (ship->deckCount != 0)
            {
                offset = ship->deck[Util::getRandomUInt(static_cast<uint32_t>(ship->deckCount) - 1)];
                offset.x += Util::getRandomFloat(-1.0f, 1.0f);
                offset.y += Util::getRandomFloat(-1.0f, 1.0f);
            }

            player->stopMoving();
            transporter->AddPassenger(player, offset);
            if (player->GetTransport() != transporter)
                return;

            // from now on the ship moves the bot, as it does with every passenger
            float x = offset.x;
            float y = offset.y;
            float z = offset.z;
            float o = offset.o;
            transporter->calculatePassengerPosition(x, y, z, &o);
            player->SetPosition(x, y, z, o);

            m_rides.fetch_add(1, std::memory_order_relaxed);
        });
    }

    void BotTravel::queueLeaving(Player& bot, LocationVector const& dock)
    {
        WorldMap* map = bot.getWorldMap();
        if (map == nullptr)
            return;

        const uint32_t guidLow = bot.getGuidLow();

        map->queueMapTask([map, guidLow, dock]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending())
                return;

            Transporter* transporter = player->GetTransport();
            if (transporter == nullptr)
                return;

            const LocationVector landing = findLanding(*map, dock);

            transporter->RemovePassenger(player);
            player->teleport(landing, map);
        });
    }
}
