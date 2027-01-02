/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotRoutes.hpp"

#include "Logging/Logger.hpp"
#include "MapDefines.h"

#include <DetourAlloc.h>
#include <DetourCommon.h>
#include <DetourNavMesh.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <map>
#include <numeric>
#include <queue>
#include <tuple>

using namespace Bots;

namespace
{
    constexpr float BorderOverlap = 0.6f;       // yards two edges share at least to be walked through
    constexpr float BorderClimb = 2.5f;         // yards up or down from one tile to the next
    constexpr float GateGap = 40.0f;            // gates to the same patch this far apart are two
    constexpr float GateWidth = 60.0f;          // one gate stands for this much of a border
    constexpr float StepWidth = 2.2f;           // yards from one side of a step to the other
    constexpr float StepRise = 1.4f;            // ... and up or down
    constexpr float StepInward = 0.6f;          // yards from the rim the two ends of a step lie
    constexpr float GroundRange = 8.0f;         // yards a place may be above or below its ground
    constexpr float LandingRange = 18.0f;       // yards from an elevator to the ground beside it
    constexpr float LandingRise = 4.0f;

    constexpr float WaterCost = 4.0f;           // a yard in water counts as this many on land
    constexpr float SteepCost = 10.0f;          // (as the path finder of the core counts it)
    constexpr float StepCost = 30.0f;           // yards a step counts as
    constexpr float RideCost = 200.0f;          // ... and an elevator
    constexpr float AvoidCost = 400.0f;         // ... and a place where a bot did not get through
    constexpr float AvoidRange = 6.0f;          // yards around it

    // What is left in a straight line counts more than what is walked: the way found is a few
    // percent longer than the best one, and found several times faster.
    constexpr float EstimateWeight = 1.25f;
    constexpr float FarEstimateWeight = 1.5f;
    constexpr float FarRange = 6000.0f;         // yards

    constexpr uint8_t ArrivalLimit = 4;         // ways into one patch that are followed further

    constexpr float IslandArea = 400.0f;        // square yards: smaller ground that nothing joins is a roof or a rock

    constexpr size_t CachedTiles = 200;
    constexpr uint16_t BorderFlag = DT_EXT_LINK;

    uint64_t gridKey(int32_t x, int32_t z)
    {
        return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z);
    }

    uint32_t rootOf(std::vector<uint32_t>& parents, uint32_t index)
    {
        while (parents[index] != index)
        {
            parents[index] = parents[parents[index]];
            index = parents[index];
        }
        return index;
    }

    void join(std::vector<uint32_t>& parents, uint32_t left, uint32_t right)
    {
        left = rootOf(parents, left);
        right = rootOf(parents, right);
        if (left != right)
            parents[std::max(left, right)] = std::min(left, right);
    }

    template <typename PointType>
    float flatSquare(PointType const& left, PointType const& right)
    {
        const float dx = left.x - right.x;
        const float dz = left.z - right.z;
        return dx * dx + dz * dz;
    }

    template <typename PointType>
    float distanceOf(PointType const& left, PointType const& right)
    {
        const float dy = left.y - right.y;
        return std::sqrt(flatSquare(left, right) + dy * dy);
    }

    /// closes a file at the end of its block
    struct FileCloser
    {
        void operator()(FILE* file) const { std::fclose(file); }
    };
    using FilePointer = std::unique_ptr<FILE, FileCloser>;

    /// one of the two places on half a yard, as a key
    uint64_t placeKey(uint32_t mapId, float x, float z)
    {
        const uint64_t halfX = static_cast<uint32_t>(static_cast<int32_t>(std::floor(x * 2.0f))) & 0xFFFFFFu;
        const uint64_t halfZ = static_cast<uint32_t>(static_cast<int32_t>(std::floor(z * 2.0f))) & 0xFFFFFFu;
        return (static_cast<uint64_t>(mapId) << 48) ^ (halfX << 24) ^ halfZ;
    }

    /// the height of a triangle under a place, false when the place is not over it
    bool heightInTriangle(const float* a, const float* b, const float* c, float x, float z, float& height)
    {
        const float area = (b[2] - c[2]) * (a[0] - c[0]) + (c[0] - b[0]) * (a[2] - c[2]);
        if (std::fabs(area) < 0.0001f)
            return false;

        const float partA = ((b[2] - c[2]) * (x - c[0]) + (c[0] - b[0]) * (z - c[2])) / area;
        const float partB = ((c[2] - a[2]) * (x - c[0]) + (a[0] - c[0]) * (z - c[2])) / area;
        const float partC = 1.0f - partA - partB;
        constexpr float Slack = -0.01f;
        if (partA < Slack || partB < Slack || partC < Slack)
            return false;

        height = a[1] * partA + b[1] * partB + c[1] * partC;
        return true;
    }
}

BotRoutes& BotRoutes::getInstance()
{
    static BotRoutes mInstance;
    return mInstance;
}

BotRoutes::~BotRoutes()
{
    stop();
}

void BotRoutes::stop()
{
    {
        std::lock_guard<std::mutex> guard(m_searchMutex);
        m_isStopped = true;
        m_searches.clear();
    }
    m_searchAdded.notify_all();

    for (std::thread& searcher : m_searchers)
        searcher.join();
    m_searchers.clear();

    if (m_reader.joinable())
        m_reader.join();
}

void BotRoutes::start(std::string tileFolder, std::vector<uint32_t> mapIds, std::vector<RouteElevator> elevators, uint32_t searchThreads)
{
    if (m_reader.joinable() || isReady())
        return;

    m_folder = std::move(tileFolder);
    m_mapIds = std::move(mapIds);
    m_elevators = std::move(elevators);
    m_reader = std::thread(&BotRoutes::readAll, this);
    for (uint32_t i = 0; i < std::max<uint32_t>(searchThreads, 1); ++i)
        m_searchers.emplace_back(&BotRoutes::searchAll, this);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Searches on their own threads

std::shared_ptr<RouteSearch const> BotRoutes::search(uint32_t mapId, LocationVector const& from, LocationVector const& to, std::vector<LocationVector> avoided)
{
    auto asked = std::make_shared<RouteSearch>();
    asked->mapId = mapId;
    asked->from = from;
    asked->to = to;
    asked->avoided = std::move(avoided);

    {
        std::lock_guard<std::mutex> guard(m_searchMutex);
        m_searches.push_back(asked);
    }
    m_searchAdded.notify_one();
    return asked;
}

void BotRoutes::searchAll()
{
    for (;;)
    {
        std::shared_ptr<RouteSearch> asked;
        {
            std::unique_lock<std::mutex> lock(m_searchMutex);
            m_searchAdded.wait(lock, [this] { return m_isStopped || !m_searches.empty(); });
            if (m_isStopped)
                return;

            asked = std::move(m_searches.front());
            m_searches.pop_front();
        }

        // the bot has another goal by now, or is gone
        if (asked.use_count() == 1)
            continue;

        const auto begun = std::chrono::steady_clock::now();
        asked->reach = find(asked->mapId, asked->from, asked->to, asked->legs, asked->avoided);
        asked->microseconds = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - begun).count());
        asked->isDone.store(true, std::memory_order_release);
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Reading the tiles

void BotRoutes::readAll()
{
    const auto startedAt = std::chrono::steady_clock::now();

    // the tiles of each map: MMMMXXYY.mmtile
    std::map<uint32_t, std::vector<std::pair<uint8_t, uint8_t>>> files;
    std::error_code error;
    for (auto const& entry : std::filesystem::directory_iterator(m_folder, error))
    {
        const std::string name = entry.path().filename().string();
        if (name.size() != 15 || name.compare(8, 7, ".mmtile") != 0 || name.find_first_not_of("0123456789") != 8)
            continue;

        const uint32_t mapId = static_cast<uint32_t>(std::stoul(name.substr(0, 4)));
        if (std::find(m_mapIds.begin(), m_mapIds.end(), mapId) != m_mapIds.end())
            files[mapId].emplace_back(static_cast<uint8_t>(std::stoul(name.substr(4, 2))), static_cast<uint8_t>(std::stoul(name.substr(6, 2))));
    }

    for (auto& [mapId, list] : files)
    {
        std::sort(list.begin(), list.end());

        MapRoads roads;
        if (!readMap(mapId, list, roads))
        {
            if (m_isStopped)
                return;
            continue;
        }

        ++m_summary.maps;
        m_summary.tiles += static_cast<uint32_t>(roads.tiles.size());
        m_summary.patches += static_cast<uint32_t>(roads.patches.size());
        m_summary.gates += static_cast<uint32_t>(roads.gates.size());
        m_roads.emplace(mapId, std::move(roads));
    }

    m_summary.milliseconds = static_cast<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - startedAt).count());
    m_isReady.store(true, std::memory_order_release);

    sLogger.info("TestBots : roads: {} maps with {} tiles read in {} ms: {} patches of ground, {} gates, {} steps, {} of {} elevators",
        m_summary.maps, m_summary.tiles, m_summary.milliseconds, m_summary.patches, m_summary.gates, m_summary.steps, m_summary.elevators, m_elevators.size());
}

BotRoutes::TilePointer BotRoutes::readTile(uint32_t mapId, uint8_t fileX, uint8_t fileY) const
{
    char name[32];
    std::snprintf(name, sizeof(name), "%04u%02u%02u.mmtile", mapId, static_cast<unsigned>(fileX), static_cast<unsigned>(fileY));

    const FilePointer file(std::fopen((m_folder + name).c_str(), "rb"));
    if (file == nullptr)
        return nullptr;

    MmapTileHeader fileHeader;
    if (std::fread(&fileHeader, sizeof(fileHeader), 1, file.get()) != 1 || fileHeader.mmapMagic != MMAP_MAGIC || fileHeader.mmapVersion != MMAP_VERSION
        || fileHeader.size < sizeof(dtMeshHeader))
    {
        return nullptr;
    }

    std::vector<unsigned char> data(fileHeader.size);
    if (std::fread(data.data(), data.size(), 1, file.get()) != 1)
        return nullptr;

    dtMeshHeader header;
    std::memcpy(&header, data.data(), sizeof(header));
    if (header.magic != DT_NAVMESH_MAGIC || header.version != DT_NAVMESH_VERSION || header.vertCount <= 0 || header.polyCount <= 0)
        return nullptr;

    // the corners and the polygons follow the header, each block on four bytes
    const size_t pointCount = static_cast<size_t>(header.vertCount);
    const size_t faceCount = static_cast<size_t>(header.polyCount);
    const size_t pointsAt = static_cast<size_t>(dtAlign4(static_cast<int>(sizeof(dtMeshHeader))));
    const size_t facesAt = pointsAt + static_cast<size_t>(dtAlign4(static_cast<int>(sizeof(float) * 3 * pointCount)));
    if (facesAt + sizeof(dtPoly) * faceCount > data.size())
        return nullptr;

    auto tile = std::make_shared<Tile>();
    tile->gridX = header.x;
    tile->gridZ = header.y;
    tile->points.resize(pointCount);
    static_assert(sizeof(Point) == sizeof(float) * 3);
    std::memcpy(tile->points.data(), data.data() + pointsAt, sizeof(Point) * pointCount);

    static_assert(DT_VERTS_PER_POLYGON == 6);
    tile->faces.resize(faceCount);
    for (size_t i = 0; i < faceCount; ++i)
    {
        dtPoly polygon;
        std::memcpy(&polygon, data.data() + facesAt + sizeof(dtPoly) * i, sizeof(dtPoly));

        Face& face = tile->faces[i];
        face.count = std::min<uint8_t>(polygon.vertCount, DT_VERTS_PER_POLYGON);
        std::copy(std::begin(polygon.verts), std::end(polygon.verts), face.corners.begin());
        std::copy(std::begin(polygon.neis), std::end(polygon.neis), face.beyond.begin());

        if (polygon.getType() != DT_POLYTYPE_GROUND || face.count < 3
            || std::any_of(face.corners.begin(), face.corners.begin() + face.count, [pointCount](uint16_t corner) { return corner >= pointCount; }))
        {
            continue;
        }

        switch (polygon.getArea())
        {
            case NAV_AREA_GROUND:
                face.surface = Surface::Land;
                break;
            case NAV_AREA_GROUND_STEEP:
                face.surface = Surface::Steep;
                break;
            case NAV_AREA_WATER:
                face.surface = Surface::Water;
                break;
            default:
                break;
        }
    }

    splitIntoPatches(*tile);
    return tile;
}

// Faces of one surface that share an edge are one patch. The numbers depend on the file
// alone: a tile that is read again later has the same ones.
void BotRoutes::splitIntoPatches(Tile& tile)
{
    const uint32_t count = static_cast<uint32_t>(tile.faces.size());
    std::vector<uint32_t> parents(count);
    std::iota(parents.begin(), parents.end(), 0u);

    for (uint32_t i = 0; i < count; ++i)
    {
        Face const& face = tile.faces[i];
        if (face.surface == Surface::Closed)
            continue;

        for (uint8_t edge = 0; edge < face.count; ++edge)
        {
            const uint16_t beyond = face.beyond[edge];
            if (beyond != 0 && (beyond & BorderFlag) == 0 && beyond <= count && tile.faces[beyond - 1].surface == face.surface)
                join(parents, i, beyond - 1u);
        }
    }

    // (the root of a patch is its first face)
    for (uint32_t i = 0; i < count; ++i)
    {
        Face& face = tile.faces[i];
        if (face.surface == Surface::Closed)
            continue;

        const uint32_t root = rootOf(parents, i);
        if (root == i)
        {
            face.patch = static_cast<uint32_t>(tile.patches.size());
            tile.patches.push_back(face.surface);
        }
        else
        {
            face.patch = tile.faces[root].patch;
        }
    }
}

// Square yards of each patch, seen from above.
std::vector<float> BotRoutes::measurePatches(Tile const& tile)
{
    std::vector<float> areas(tile.patches.size(), 0.0f);
    for (Face const& face : tile.faces)
    {
        if (face.surface == Surface::Closed)
            continue;

        Point const& a = tile.points[face.corners[0]];
        for (uint8_t i = 2; i < face.count; ++i)
        {
            Point const& b = tile.points[face.corners[i - 1]];
            Point const& c = tile.points[face.corners[i]];
            areas[face.patch] += std::fabs((b.x - a.x) * (c.z - a.z) - (c.x - a.x) * (b.z - a.z)) / 2.0f;
        }
    }
    return areas;
}

// Inside of a tile: the shores, and the feet of steep ground.
void BotRoutes::findInnerGates(Tile const& tile, uint32_t firstPatch, std::vector<FoundGate>& found)
{
    std::map<std::pair<uint32_t, uint32_t>, std::vector<Point>> known;

    const uint32_t count = static_cast<uint32_t>(tile.faces.size());
    for (Face const& face : tile.faces)
    {
        if (face.surface == Surface::Closed)
            continue;

        for (uint8_t edge = 0; edge < face.count; ++edge)
        {
            const uint16_t beyond = face.beyond[edge];
            if (beyond == 0 || (beyond & BorderFlag) != 0 || beyond > count)
                continue;

            Face const& other = tile.faces[beyond - 1];
            if (other.surface == Surface::Closed || other.patch <= face.patch)
                continue;

            Point const& a = tile.points[face.corners[edge]];
            Point const& b = tile.points[face.corners[(edge + 1) % face.count]];
            const Point middle{ (a.x + b.x) / 2.0f, (a.y + b.y) / 2.0f, (a.z + b.z) / 2.0f };

            std::vector<Point>& places = known[{ face.patch, other.patch }];
            if (std::any_of(places.begin(), places.end(), [&middle](Point const& place) { return flatSquare(place, middle) < GateGap * GateGap; }))
                continue;

            places.push_back(middle);

            Gate gate;
            gate.place = middle;
            gate.exit = middle;
            gate.to = firstPatch + other.patch;
            found.emplace_back(firstPatch + face.patch, gate);
            gate.to = firstPatch + face.patch;
            found.emplace_back(firstPatch + other.patch, gate);
        }
    }
}

// The edges on the four borders of a tile: 0 and 2 where x and z grow, 1 and 3 opposite of them.
void BotRoutes::findBorderEdges(Tile const& tile, uint32_t firstPatch, std::array<std::vector<BorderEdge>, 4>& sides)
{
    for (Face const& face : tile.faces)
    {
        if (face.surface == Surface::Closed)
            continue;

        for (uint8_t edge = 0; edge < face.count; ++edge)
        {
            if ((face.beyond[edge] & BorderFlag) == 0)
                continue;

            // the mesh counts eight directions, the straight ones are 0, 2, 4 and 6
            size_t side = 0;
            switch (face.beyond[edge] & 0xFF)
            {
                case 0: side = 0; break;
                case 4: side = 1; break;
                case 2: side = 2; break;
                case 6: side = 3; break;
                default: continue;
            }

            const bool isAlongZ = side < 2;
            Point const* low = &tile.points[face.corners[edge]];
            Point const* high = &tile.points[face.corners[(edge + 1) % face.count]];
            if (isAlongZ ? low->z > high->z : low->x > high->x)
                std::swap(low, high);

            BorderEdge border;
            border.patch = firstPatch + face.patch;
            border.low = isAlongZ ? low->z : low->x;
            border.high = isAlongZ ? high->z : high->x;
            border.lowHeight = low->y;
            border.highHeight = high->y;
            border.across = isAlongZ ? low->x : low->z;
            sides[side].push_back(border);
        }
    }

    for (std::vector<BorderEdge>& side : sides)
        std::sort(side.begin(), side.end(), [](BorderEdge const& left, BorderEdge const& right) { return left.low < right.low; });
}

// Where the ground on one side of a border goes on at the same height on the other side.
void BotRoutes::findBorderGates(std::vector<BorderEdge> const& mine, std::vector<BorderEdge> const& theirs, bool isAlongZ, std::vector<FoundGate>& found)
{
    struct Contact
    {
        uint32_t from;
        uint32_t to;
        float along;
        float height;
        float across;
    };

    const auto heightAt = [](BorderEdge const& edge, float along)
    {
        const float length = edge.high - edge.low;
        return length < 0.001f ? edge.lowHeight : edge.lowHeight + (edge.highHeight - edge.lowHeight) * (along - edge.low) / length;
    };

    // (both lists begin with the lowest edge: what ends before this one is not looked at again)
    float longest = 0.0f;
    for (BorderEdge const& edge : theirs)
        longest = std::max(longest, edge.high - edge.low);

    std::vector<Contact> contacts;
    size_t first = 0;
    for (BorderEdge const& edge : mine)
    {
        while (first < theirs.size() && theirs[first].low + longest < edge.low)
            ++first;

        for (size_t i = first; i < theirs.size() && theirs[i].low < edge.high; ++i)
        {
            BorderEdge const& other = theirs[i];
            const float low = std::max(edge.low, other.low);
            const float high = std::min(edge.high, other.high);
            if (high - low < BorderOverlap)
                continue;

            const float along = (low + high) / 2.0f;
            const float height = heightAt(edge, along);
            if (std::fabs(height - heightAt(other, along)) <= BorderClimb)
                contacts.push_back({ edge.patch, other.patch, along, height, edge.across });
        }
    }

    std::sort(contacts.begin(), contacts.end(), [](Contact const& left, Contact const& right)
    {
        return std::tie(left.from, left.to, left.along) < std::tie(right.from, right.to, right.along);
    });

    // One gate for a stretch of the border. A long stretch gets several: with one in the middle
    // of 500 yards, who walks along the end of it goes far out of the way.
    for (size_t begin = 0; begin < contacts.size();)
    {
        size_t end = begin + 1;
        while (end < contacts.size() && contacts[end].from == contacts[begin].from && contacts[end].to == contacts[begin].to
            && contacts[end].along - contacts[end - 1].along <= GateGap && contacts[end].along - contacts[begin].along <= GateWidth)
        {
            ++end;
        }

        Contact const& middle = contacts[begin + (end - begin) / 2];
        Gate gate;
        gate.place = isAlongZ ? Point{ middle.across, middle.height, middle.along } : Point{ middle.along, middle.height, middle.across };
        gate.exit = gate.place;
        gate.to = middle.to;
        found.emplace_back(middle.from, gate);
        gate.to = middle.from;
        found.emplace_back(middle.to, gate);

        begin = end;
    }
}

// Two rims that lie against each other and are not joined: a kerb, a sill, the end of a ramp.
// The nearest corners for each two patches, each moved a little onto its own ground.
void BotRoutes::findSteps(Tile const& tile, uint32_t firstPatch, std::vector<FoundGate>& found)
{
    struct Corner
    {
        Point place;
        uint32_t face;
    };

    std::unordered_map<uint64_t, std::vector<Corner>> cells;
    const auto cellOf = [](float value) { return static_cast<int32_t>(std::floor(value / StepWidth)); };

    std::vector<Corner> rim;
    for (uint32_t i = 0; i < tile.faces.size(); ++i)
    {
        Face const& face = tile.faces[i];
        if (face.surface == Surface::Closed || face.surface == Surface::Water)
            continue;

        for (uint8_t edge = 0; edge < face.count; ++edge)
        {
            if (face.beyond[edge] != 0)
                continue;

            for (const uint8_t end : { edge, static_cast<uint8_t>((edge + 1) % face.count) })
            {
                const Corner corner{ tile.points[face.corners[end]], i };
                rim.push_back(corner);
                cells[gridKey(cellOf(corner.place.x), cellOf(corner.place.z))].push_back(corner);
            }
        }
    }

    struct Pair
    {
        float measure;
        Corner mine;
        Corner theirs;
    };
    std::map<std::pair<uint32_t, uint32_t>, Pair> nearest;

    for (Corner const& corner : rim)
    {
        const uint32_t patch = tile.faces[corner.face].patch;
        for (int32_t x = -1; x <= 1; ++x)
        {
            for (int32_t z = -1; z <= 1; ++z)
            {
                const auto cell = cells.find(gridKey(cellOf(corner.place.x) + x, cellOf(corner.place.z) + z));
                if (cell == cells.end())
                    continue;

                for (Corner const& other : cell->second)
                {
                    const uint32_t otherPatch = tile.faces[other.face].patch;
                    if (otherPatch <= patch)
                        continue;

                    const float rise = std::fabs(corner.place.y - other.place.y);
                    const float side = flatSquare(corner.place, other.place);
                    if (side > StepWidth * StepWidth || rise > StepRise)
                        continue;

                    const float measure = side + rise * rise;
                    const auto [itr, isNew] = nearest.try_emplace({ patch, otherPatch }, Pair{ measure, corner, other });
                    if (!isNew && measure < itr->second.measure)
                        itr->second = { measure, corner, other };
                }
            }
        }
    }

    const auto inward = [&tile](Corner const& corner)
    {
        Face const& face = tile.faces[corner.face];
        Point middle;
        for (uint8_t i = 0; i < face.count; ++i)
        {
            middle.x += tile.points[face.corners[i]].x / face.count;
            middle.y += tile.points[face.corners[i]].y / face.count;
            middle.z += tile.points[face.corners[i]].z / face.count;
        }

        const float length = distanceOf(corner.place, middle);
        const float part = length > StepInward ? StepInward / length : 1.0f;
        return Point{ corner.place.x + (middle.x - corner.place.x) * part, corner.place.y + (middle.y - corner.place.y) * part, corner.place.z + (middle.z - corner.place.z) * part };
    };

    for (auto const& [patches, pair] : nearest)
    {
        Gate gate;
        gate.kind = RouteKind::Step;
        gate.place = inward(pair.mine);
        gate.exit = inward(pair.theirs);
        gate.to = firstPatch + patches.second;
        found.emplace_back(firstPatch + patches.first, gate);

        std::swap(gate.place, gate.exit);
        gate.to = firstPatch + patches.first;
        found.emplace_back(firstPatch + patches.second, gate);
    }
}

bool BotRoutes::readMap(uint32_t mapId, std::vector<std::pair<uint8_t, uint8_t>> const& files, MapRoads& roads)
{
    char name[32];
    std::snprintf(name, sizeof(name), "%04u.mmap", mapId);
    {
        const FilePointer file(std::fopen((m_folder + name).c_str(), "rb"));
        MmapMapHeader header;
        dtNavMeshParams params;
        if (file == nullptr || std::fread(&header, sizeof(header), 1, file.get()) != 1 || !header.isCurrent() || std::fread(&params, sizeof(params), 1, file.get()) != 1
            || params.tileWidth <= 0.0f || params.tileHeight <= 0.0f)
        {
            return false;
        }

        roads.origin = { params.orig[0], params.orig[1], params.orig[2] };
        roads.tileWidth = params.tileWidth;
        roads.tileHeight = params.tileHeight;
    }

    std::vector<FoundGate> found;
    std::vector<FoundGate> steps;
    std::vector<float> areas;
    std::unordered_map<uint64_t, std::array<std::vector<BorderEdge>, 4>> borders;

    for (auto const& [fileX, fileY] : files)
    {
        if (m_isStopped)
            return false;

        const TilePointer tile = readTile(mapId, fileX, fileY);
        if (tile == nullptr)
            continue;

        TileEntry entry;
        entry.firstPatch = static_cast<uint32_t>(roads.patches.size());
        entry.patchCount = static_cast<uint32_t>(tile->patches.size());
        entry.fileX = fileX;
        entry.fileY = fileY;

        const uint64_t key = gridKey(tile->gridX, tile->gridZ);
        roads.tiles[key] = entry;
        for (const Surface surface : tile->patches)
        {
            Patch patch;
            patch.surface = surface;
            roads.patches.push_back(patch);
        }

        const std::vector<float> tileAreas = measurePatches(*tile);
        areas.insert(areas.end(), tileAreas.begin(), tileAreas.end());

        findInnerGates(*tile, entry.firstPatch, found);
        findBorderEdges(*tile, entry.firstPatch, borders[key]);
        findSteps(*tile, entry.firstPatch, steps);
    }

    for (auto const& [key, sides] : borders)
    {
        const int32_t x = static_cast<int32_t>(static_cast<uint32_t>(key >> 32));
        const int32_t z = static_cast<int32_t>(static_cast<uint32_t>(key));
        if (const auto next = borders.find(gridKey(x + 1, z)); next != borders.end())
            findBorderGates(sides[0], next->second[1], true, found);
        if (const auto next = borders.find(gridKey(x, z + 1)); next != borders.end())
            findBorderGates(sides[2], next->second[3], false, found);
    }

    for (uint32_t i = 0; i < m_elevators.size(); ++i)
    {
        RouteElevator const& elevator = m_elevators[i];
        if (elevator.mapId != mapId)
            continue;

        Gate up;
        up.kind = RouteKind::Ride;
        up.elevator = i;
        const uint32_t low = locateBeside(mapId, roads, elevator.low, up.place);
        const uint32_t high = locateBeside(mapId, roads, elevator.high, up.exit);
        if (low == None || high == None || low == high)
            continue;

        Gate down = up;
        std::swap(down.place, down.exit);
        up.to = high;
        down.to = low;
        found.emplace_back(low, up);
        found.emplace_back(high, down);
        ++m_summary.elevators;
    }

    // What hangs together. A step only counts where nothing else joins its two sides: else it
    // would be a way through the wall of a house that has a door.
    std::vector<uint32_t> parents(roads.patches.size());
    std::iota(parents.begin(), parents.end(), 0u);
    for (auto const& [from, gate] : found)
        join(parents, from, gate.to);

    {
        std::vector<uint32_t> before(parents.size());
        for (uint32_t i = 0; i < before.size(); ++i)
            before[i] = rootOf(parents, i);

        for (FoundGate const& step : steps)
        {
            if (before[step.first] == before[step.second.to])
                continue;

            join(parents, step.first, step.second.to);
            found.push_back(step);
            ++m_summary.steps;
        }
    }

    for (uint32_t i = 0; i < roads.patches.size(); ++i)
        roads.patches[i].land = rootOf(parents, i);

    // nobody walks to a roof or from one rock to the next
    std::vector<float> landAreas(roads.patches.size(), 0.0f);
    for (uint32_t i = 0; i < roads.patches.size(); ++i)
        landAreas[roads.patches[i].land] += areas[i];
    std::erase_if(found, [&roads, &landAreas](FoundGate const& gate) { return landAreas[roads.patches[gate.first].land] < IslandArea; });

    // what hangs together without a climb
    std::iota(parents.begin(), parents.end(), 0u);
    for (auto const& [from, gate] : found)
    {
        if (roads.patches[from].surface != Surface::Steep && roads.patches[gate.to].surface != Surface::Steep)
            join(parents, from, gate.to);
    }
    for (uint32_t i = 0; i < roads.patches.size(); ++i)
        roads.patches[i].road = rootOf(parents, i);

    std::stable_sort(found.begin(), found.end(), [](FoundGate const& left, FoundGate const& right) { return left.first < right.first; });
    roads.gates.reserve(found.size());
    for (auto const& [from, gate] : found)
    {
        Patch& patch = roads.patches[from];
        if (patch.gateCount == 0)
            patch.firstGate = static_cast<uint32_t>(roads.gates.size());
        ++patch.gateCount;

        StoredGate stored;
        stored.to = gate.to;
        stored.place = gate.place;
        if (gate.kind != RouteKind::Walk)
        {
            stored.crossing = static_cast<uint32_t>(roads.crossings.size());
            roads.crossings.push_back({ gate.exit, gate.kind, gate.elevator });
        }
        roads.gates.push_back(stored);
    }
    roads.patches.shrink_to_fit();
    roads.crossings.shrink_to_fit();

    return !roads.tiles.empty();
}

//////////////////////////////////////////////////////////////////////////////////////////
// Questions

BotRoutes::TilePointer BotRoutes::getTile(uint32_t mapId, TileEntry const& entry)
{
    const uint64_t key = (static_cast<uint64_t>(mapId) << 16) | (static_cast<uint64_t>(entry.fileX) << 8) | entry.fileY;
    {
        std::lock_guard<std::mutex> guard(m_cacheMutex);
        if (const auto itr = m_cacheIndex.find(key); itr != m_cacheIndex.end())
        {
            m_cache.splice(m_cache.begin(), m_cache, itr->second);
            return itr->second->second;
        }
    }

    // (read without the lock: two threads may read the same tile, the second one is thrown away)
    TilePointer tile = readTile(mapId, entry.fileX, entry.fileY);
    if (tile == nullptr || tile->patches.size() != entry.patchCount)
        return nullptr;

    std::lock_guard<std::mutex> guard(m_cacheMutex);
    if (const auto itr = m_cacheIndex.find(key); itr != m_cacheIndex.end())
        return itr->second->second;

    m_cache.emplace_front(key, tile);
    m_cacheIndex[key] = m_cache.begin();
    if (m_cache.size() > CachedTiles)
    {
        m_cacheIndex.erase(m_cache.back().first);
        m_cache.pop_back();
    }

    return tile;
}

BotRoutes::MapRoads const* BotRoutes::getRoads(uint32_t mapId) const
{
    if (!isReady())
        return nullptr;

    const auto itr = m_roads.find(mapId);
    return itr != m_roads.end() ? &itr->second : nullptr;
}

BotRoutes::TileEntry const* BotRoutes::findTile(MapRoads const& roads, Point const& point)
{
    const int32_t x = static_cast<int32_t>(std::floor((point.x - roads.origin.x) / roads.tileWidth));
    const int32_t z = static_cast<int32_t>(std::floor((point.z - roads.origin.z) / roads.tileHeight));
    const auto itr = roads.tiles.find(gridKey(x, z));
    return itr != roads.tiles.end() ? &itr->second : nullptr;
}

// The patch a place stands on: of all faces over or under it the one nearest in height, else
// the nearest corner around it.
uint32_t BotRoutes::locate(uint32_t mapId, MapRoads const& roads, LocationVector const& place)
{
    const Point point{ place.y, place.z, place.x };
    TileEntry const* entry = findTile(roads, point);
    const TilePointer tile = entry != nullptr ? getTile(mapId, *entry) : nullptr;
    if (tile == nullptr)
        return None;

    uint32_t patch = None;
    float off = GroundRange;
    uint32_t besidePatch = None;
    float beside = GroundRange * GroundRange;

    for (Face const& face : tile->faces)
    {
        if (face.surface == Surface::Closed)
            continue;

        const float* corners[6];
        bool isLeft = true;
        bool isRight = true;
        bool isBelow = true;
        bool isAbove = true;
        for (uint8_t i = 0; i < face.count; ++i)
        {
            Point const& corner = tile->points[face.corners[i]];
            corners[i] = &corner.x;
            isLeft = isLeft && corner.x < point.x - GroundRange;
            isRight = isRight && corner.x > point.x + GroundRange;
            isBelow = isBelow && corner.z < point.z - GroundRange;
            isAbove = isAbove && corner.z > point.z + GroundRange;
        }
        if (isLeft || isRight || isBelow || isAbove)
            continue;

        for (uint8_t i = 2; i < face.count; ++i)
        {
            float height = 0.0f;
            if (!heightInTriangle(corners[0], corners[i - 1], corners[i], point.x, point.z, height))
                continue;

            const float difference = std::fabs(height - point.y);
            if (difference < off)
            {
                off = difference;
                patch = face.patch;
            }
            break;
        }

        if (patch != None)
            continue;

        for (uint8_t i = 0; i < face.count; ++i)
        {
            const float distance = distanceOf(tile->points[face.corners[i]], point);
            if (distance * distance < beside)
            {
                beside = distance * distance;
                besidePatch = face.patch;
            }
        }
    }

    if (patch == None)
        patch = besidePatch;

    return patch != None ? entry->firstPatch + patch : None;
}

// The ground next to a place that is not on it, as the platform of an elevator. With a land:
// only ground of that one.
uint32_t BotRoutes::locateBeside(uint32_t mapId, MapRoads const& roads, LocationVector const& place, Point& landing, uint32_t land/* = None*/)
{
    const Point point{ place.y, place.z, place.x };
    TileEntry const* entry = findTile(roads, point);
    const TilePointer tile = entry != nullptr ? getTile(mapId, *entry) : nullptr;
    if (tile == nullptr)
        return None;

    uint32_t patch = None;
    float nearest = LandingRange;
    for (Face const& face : tile->faces)
    {
        if (face.surface != Surface::Land || (land != None && roads.patches[entry->firstPatch + face.patch].land != land))
            continue;

        Point middle;
        for (uint8_t i = 0; i < face.count; ++i)
        {
            Point const& corner = tile->points[face.corners[i]];
            middle.x += corner.x / face.count;
            middle.y += corner.y / face.count;
            middle.z += corner.z / face.count;
        }

        for (uint8_t i = 0; i < face.count; ++i)
        {
            Point const& corner = tile->points[face.corners[i]];
            const float distance = distanceOf(corner, point);
            if (std::fabs(corner.y - point.y) > LandingRise || distance >= nearest)
                continue;

            // a yard and a half in from the rim
            const float part = std::min(1.5f / std::max(distanceOf(corner, middle), 0.01f), 0.5f);
            nearest = distance;
            patch = face.patch;
            landing = { corner.x + (middle.x - corner.x) * part, corner.y + (middle.y - corner.y) * part, corner.z + (middle.z - corner.z) * part };
        }
    }

    return patch != None ? entry->firstPatch + patch : None;
}

bool BotRoutes::isBlocked(uint32_t mapId, Point const& place)
{
    std::lock_guard<std::mutex> guard(m_blockedMutex);
    return !m_blocked.empty() && m_blocked.contains(placeKey(mapId, place.z, place.x));
}

void BotRoutes::blockStep(uint32_t mapId, LocationVector const& place)
{
    std::lock_guard<std::mutex> guard(m_blockedMutex);
    m_blocked.insert(placeKey(mapId, place.x, place.y));
}

// The cheapest way from gate to gate. What is left in a straight line is the estimate, so the
// search looks toward the goal first. A patch is followed further from the few best ways into
// it: a wide one has dozens of gates, and every way in times every way out is too much.
RoadReach BotRoutes::find(uint32_t mapId, LocationVector const& from, LocationVector const& to, std::vector<RouteLeg>& legs, std::span<LocationVector const> avoided)
{
    legs.clear();

    MapRoads const* roads = getRoads(mapId);
    if (roads == nullptr)
        return RoadReach::Unknown;

    uint32_t start = locate(mapId, *roads, from);
    uint32_t goal = locate(mapId, *roads, to);
    if (start == None || goal == None)
        return RoadReach::Unknown;

    Point first{ from.y, from.z, from.x };
    Point last{ to.y, to.z, to.x };

    // one of them on loose ground
    bool isBesideStart = false;
    bool isBesideGoal = false;
    if (roads->patches[start].land != roads->patches[goal].land)
    {
        Point landing;
        if (const uint32_t beside = locateBeside(mapId, *roads, to, landing, roads->patches[start].land); beside != None)
        {
            isBesideGoal = true;
            goal = beside;
            last = landing;
        }
        else if (const uint32_t other = locateBeside(mapId, *roads, from, landing, roads->patches[goal].land); other != None)
        {
            isBesideStart = true;
            start = other;
            first = landing;
        }
        else
        {
            return RoadReach::No;
        }
    }

    const auto legTo = [](Point const& point)
    {
        RouteLeg leg;
        leg.to = LocationVector(point.z, point.x, point.y, 0.0f);
        leg.exit = leg.to;
        return leg;
    };
    if (isBesideStart)
        legs.push_back(legTo(first));
    if (start == goal)
    {
        if (isBesideGoal)
            legs.push_back(legTo(last));
        return RoadReach::Yes;
    }

    // no climb while there is a road, however long it is
    const bool mayClimb = roads->patches[start].road != roads->patches[goal].road;

    struct Arrival
    {
        uint32_t gate;          // through which it came, None: the start
        uint32_t patch;
        uint32_t before;        // index of the arrival before
        float cost;
    };
    struct Open
    {
        float estimate;
        uint32_t arrival;
        bool operator>(Open const& other) const { return estimate > other.estimate; }
    };

    const float estimateWeight = distanceOf(first, last) > FarRange ? FarEstimateWeight : EstimateWeight;

    std::vector<Arrival> arrivals;
    std::unordered_map<uint32_t, float> gateCost;
    std::unordered_map<uint32_t, uint8_t> followed;
    std::priority_queue<Open, std::vector<Open>, std::greater<Open>> open;

    const auto factorOf = [roads](uint32_t patch)
    {
        switch (roads->patches[patch].surface)
        {
            case Surface::Water:
                return WaterCost;
            case Surface::Steep:
                return SteepCost;
            default:
                return 1.0f;
        }
    };

    const auto exitOf = [roads](StoredGate const& gate)
    {
        return gate.crossing == None ? gate.place : roads->crossings[gate.crossing].exit;
    };

    arrivals.push_back({ None, start, None, 0.0f });
    open.push({ distanceOf(first, last) * estimateWeight, 0 });

    uint32_t reached = None;
    while (!open.empty())
    {
        const uint32_t index = open.top().arrival;
        open.pop();

        const Arrival here = arrivals[index];
        if (here.patch == goal && here.gate == None - 1)
        {
            reached = here.before;
            break;
        }

        uint8_t& visits = followed[here.patch];
        if (visits >= ArrivalLimit)
            continue;
        ++visits;

        const Point at = here.gate == None ? first : exitOf(roads->gates[here.gate]);
        const float factor = factorOf(here.patch);

        // the last stretch is an arrival of its own: another way in may have a shorter one
        if (here.patch == goal)
        {
            const float cost = here.cost + distanceOf(at, last) * factor;
            arrivals.push_back({ None - 1, goal, index, cost });
            open.push({ cost, static_cast<uint32_t>(arrivals.size()) - 1 });
            followed[goal] = 0;
            continue;
        }

        Patch const& patch = roads->patches[here.patch];
        for (uint32_t i = patch.firstGate; i < patch.firstGate + patch.gateCount; ++i)
        {
            StoredGate const& gate = roads->gates[i];
            const RouteKind kind = gate.crossing == None ? RouteKind::Walk : roads->crossings[gate.crossing].kind;
            if (!mayClimb && roads->patches[gate.to].surface == Surface::Steep)
                continue;
            if (kind == RouteKind::Step && isBlocked(mapId, gate.place))
                continue;

            float cost = here.cost + distanceOf(at, gate.place) * factor;
            if (kind == RouteKind::Step)
                cost += StepCost;
            else if (kind == RouteKind::Ride)
                cost += RideCost;

            for (LocationVector const& place : avoided)
            {
                if (distanceOf(gate.place, Point{ place.y, place.z, place.x }) < AvoidRange)
                    cost += AvoidCost;
            }

            const auto [itr, isNew] = gateCost.try_emplace(i, cost);
            if (!isNew)
            {
                if (itr->second <= cost)
                    continue;
                itr->second = cost;
            }

            arrivals.push_back({ i, gate.to, index, cost });
            open.push({ cost + distanceOf(exitOf(gate), last) * estimateWeight, static_cast<uint32_t>(arrivals.size()) - 1 });
        }
    }

    // (only a blocked step, or a patch left after its first ways in, can be the reason)
    if (reached == None)
    {
        legs.clear();
        return RoadReach::No;
    }

    const size_t firstLeg = legs.size();

    for (uint32_t index = reached; arrivals[index].gate != None; index = arrivals[index].before)
    {
        StoredGate const& gate = roads->gates[arrivals[index].gate];
        const Point exit = exitOf(gate);

        RouteLeg leg;
        if (gate.crossing != None)
        {
            leg.kind = roads->crossings[gate.crossing].kind;
            leg.elevator = roads->crossings[gate.crossing].elevator;
        }
        leg.to = LocationVector(gate.place.z, gate.place.x, gate.place.y, 0.0f);
        leg.exit = LocationVector(exit.z, exit.x, exit.y, 0.0f);
        legs.push_back(leg);
    }

    std::reverse(legs.begin() + static_cast<std::ptrdiff_t>(firstLeg), legs.end());
    if (isBesideGoal)
        legs.push_back(legTo(last));

    return RoadReach::Yes;
}
