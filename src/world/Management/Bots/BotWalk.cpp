/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotWalk.hpp"

#include "Management/TransporterHandler.hpp"
#include "Movement/MovementManager.h"
#include "Movement/PathGenerator.h"
#include "Movement/Spline/MoveSpline.h"
#include "Movement/Spline/MoveSplineInit.h"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/MySQLStructures.h"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

using namespace Bots;

namespace
{
    constexpr uint32_t Continents[] = { 0, 1, 530, 571 };
    constexpr uint32_t Battlegrounds[] = { 30, 489, 529, 566, 607, 628, 726, 761 };     // (a build has those it has tiles of)

    constexpr float GoalMoved = 20.0f;          // yards a goal may move before the way is looked for again
    constexpr float GateReached = 10.0f;        // yards to a gate at which the next one is the aim
    constexpr float EdgeReached = 3.0f;         // ... to a step or an elevator
    constexpr float GateHeight = 12.0f;
    constexpr float StretchLength = 150.0f;     // yards of one order to move: the path finder of the core ends at 290
    constexpr float AheadRange = 8.0f;          // yards a bot moves to have got ahead

    constexpr uint32_t StuckTime = 15000;       // ms without getting ahead
    constexpr uint32_t PauseTime = 5000;        // ms without a step after which a walk begins anew
    constexpr uint32_t RetryTime = 60000;       // ms until a way is looked for again that was not found
    constexpr uint32_t UnknownTime = 10000;     // ... and when the bot stood on no ground
    constexpr uint8_t MaxFailures = 3;

    constexpr uint32_t RideLimit = 120000;      // ms from the first step at an elevator to the last
    constexpr uint32_t BoardTime = 3000;        // ms the platform still has to stand when a bot walks onto it
    constexpr float PlatformRange = 14.0f;      // yards from the middle of a platform: the bot is on it
    constexpr float PlatformOff = 1.0f;         // yards from its stop at which a platform is there
    constexpr float MinLift = 8.0f;             // a platform that moves less is a door or a button
    constexpr float MaxSideways = 4.0f;         // ... and one that moves to the side is no elevator

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    uint32_t stamp(uint32_t time)
    {
        return std::max<uint32_t>(time, 1);
    }

    float flatDistance(LocationVector const& left, LocationVector const& right)
    {
        return std::hypot(left.x - right.x, left.y - right.y);
    }

    /// The height of a platform at a time, over the place it was put at. The clients move it
    /// by the time of the server, the same for everybody.
    float platformOffset(TransportAnimation const& animation, uint32_t time)
    {
        const uint32_t at = time % animation.TotalTime;
        const auto next = animation.Path.lower_bound(at);
        if (next == animation.Path.end())
            return animation.Path.rbegin()->second->Pos.Z;
        if (next == animation.Path.begin() || next->first == at)
            return next->second->Pos.Z;

        const auto last = std::prev(next);
        const float part = static_cast<float>(at - last->first) / static_cast<float>(next->first - last->first);
        return last->second->Pos.Z + (next->second->Pos.Z - last->second->Pos.Z) * part;
    }

    /// a straight line from where the bot is, without the path finder
    void moveStraight(Player& bot, LocationVector const& place, uint32_t moveId, float velocity = 0.0f)
    {
        MovementMgr::MoveSplineInit init(&bot);
        init.MoveTo(place.x, place.y, place.z, false);
        if (velocity > 0.0f)
            init.SetVelocity(velocity);

        bot.getMovementManager()->launchMoveSpline(std::move(init), moveId, MOTION_PRIORITY_NORMAL, POINT_MOTION_TYPE);
    }
}

BotWalk& BotWalk::getInstance()
{
    static BotWalk mInstance;
    return mInstance;
}

void BotWalk::build()
{
    if (!worldConfig.terrainCollision.isPathfindingEnabled)
        return;

    // the elevators: platforms that move up and down where they stand
    std::vector<RouteElevator> elevators;
    for (const uint32_t mapId : Continents)
    {
        if (mapId >= sMySQLStore._gameobjectSpawnsStore.size())
            continue;

        for (auto const* spawn : sMySQLStore._gameobjectSpawnsStore[mapId])
        {
            GameObjectProperties const* properties = sMySQLStore.getGameObjectProperties(spawn->entry);
            if (properties == nullptr || properties->type != GAMEOBJECT_TYPE_TRANSPORT)
                continue;

            TransportAnimation const* animation = sTransportHandler.getTransportAnimInfo(spawn->entry);
            if (animation == nullptr || animation->Path.empty() || animation->TotalTime == 0)
                continue;

            float low = animation->Path.begin()->second->Pos.Z;
            float high = low;
            float sideways = 0.0f;
            for (auto const& [time, node] : animation->Path)
            {
                low = std::min(low, node->Pos.Z);
                high = std::max(high, node->Pos.Z);
                sideways = std::max({ sideways, std::fabs(node->Pos.X), std::fabs(node->Pos.Y) });
            }
            if (high - low < MinLift || sideways > MaxSideways)
                continue;

            LocationVector const& place = spawn->spawnPoint;
            if (std::any_of(elevators.begin(), elevators.end(), [&](RouteElevator const& other)
                { return other.mapId == mapId && other.entry == spawn->entry && flatDistance(other.low, place) < 2.0f && std::fabs(other.low.z - place.z - low) < 2.0f; }))
            {
                continue;
            }

            RouteElevator elevator;
            elevator.mapId = mapId;
            elevator.entry = spawn->entry;
            elevator.low = LocationVector(place.x, place.y, place.z + low, 0.0f);
            elevator.high = LocationVector(place.x, place.y, place.z + high, 0.0f);
            elevator.baseHeight = place.z;
            elevators.push_back(elevator);
        }
    }

    std::vector<uint32_t> maps(std::begin(Continents), std::end(Continents));
    maps.insert(maps.end(), std::begin(Battlegrounds), std::end(Battlegrounds));
    sBotRoutes.start(worldConfig.server.dataDir + "mmaps/", std::move(maps), std::move(elevators));
}

void BotWalk::shutdown()
{
    sBotRoutes.stop();
}

void BotWalk::keep(WalkState& walk)
{
    if (walk.isPlanned)
        walk.steppedAt = stamp(Util::getMSTime());
}

RoadReach BotWalk::plan(Player& bot, WalkState& walk, LocationVector const& target, uint32_t now)
{
    walk.leg = 0;
    walk.ride = RideStage::None;
    walk.isPlanned = false;
    walk.mapId = bot.GetMapId();
    walk.goal = target;
    walk.mark = bot.GetPosition();
    walk.markedAt = stamp(now);
    walk.retryAt = 0;

    const RoadReach reach = sBotRoutes.find(bot.GetMapId(), bot.GetPosition(), target, walk.legs);
    if (reach == RoadReach::Yes)
    {
        ++m_routes;
        walk.isPlanned = true;
        return reach;
    }

    // (not on any ground: that may be another place in a moment)
    walk.retryAt = stamp(now + (reach == RoadReach::No ? RetryTime : UnknownTime));
    if (reach == RoadReach::No)
        ++m_noWay;
    return reach;
}

// The bot stands where it stood. First it looks for another way from here, a step it could
// not take is not used again by any bot.
WalkStep BotWalk::fail(Player& bot, WalkState& walk, uint32_t now)
{
    ++m_stuck;
    if (walk.leg < walk.legs.size() && walk.legs[walk.leg].kind == RouteKind::Step)
        sBotRoutes.blockStep(walk.mapId, walk.legs[walk.leg].to);

    const LocationVector goal = walk.goal;
    if (++walk.failures < MaxFailures && plan(bot, walk, goal, now) == RoadReach::Yes)
        return WalkStep::Busy;

    ++m_givenUp;
    walk.isPlanned = false;
    walk.failures = 0;
    walk.ride = RideStage::None;
    walk.retryAt = stamp(now + RetryTime);
    return WalkStep::Blocked;
}

WalkStep BotWalk::step(Player& bot, WalkState& walk, LocationVector const& target, uint32_t moveId)
{
    if (!sBotRoutes.isReady())
        return WalkStep::NoRoad;

    const uint32_t now = Util::getMSTime();
    const LocationVector own = bot.GetPosition();

    const bool isSameGoal = walk.mapId == bot.GetMapId() && flatDistance(walk.goal, target) <= GoalMoved && std::fabs(walk.goal.z - target.z) <= GoalMoved;
    if (!isSameGoal)
        walk.failures = 0;

    // a way that was not found stays not found for a while
    if (isSameGoal && walk.retryAt != 0 && !isReached(now, walk.retryAt))
        return WalkStep::NoRoad;

    // after a fight or a rest it may stand somewhere else, and that time does not count
    const bool isPaused = walk.steppedAt == 0 || isReached(now, walk.steppedAt + PauseTime);
    walk.steppedAt = stamp(now);

    // (put somewhere else on the map: the way begins there)
    const bool isMoved = flatDistance(own, walk.mark) > StretchLength * 2.0f;
    if (!isSameGoal || !walk.isPlanned || isPaused || isMoved)
    {
        const RoadReach reach = plan(bot, walk, target, now);
        if (reach != RoadReach::Yes)
            return reach == RoadReach::No ? WalkStep::Blocked : WalkStep::NoRoad;
    }

    // what is behind it
    while (walk.leg < walk.legs.size() && walk.legs[walk.leg].kind == RouteKind::Walk
        && flatDistance(own, walk.legs[walk.leg].to) < GateReached && std::fabs(own.z - walk.legs[walk.leg].to.z) < GateHeight)
    {
        ++walk.leg;
    }

    if (walk.leg < walk.legs.size() && walk.legs[walk.leg].kind == RouteKind::Ride
        && (walk.ride != RideStage::None || own.getExactDist(walk.legs[walk.leg].to) < EdgeReached))
    {
        const RouteLeg leg = walk.legs[walk.leg];
        return rideStep(bot, walk, leg, moveId, now);
    }

    if (own.getExactDist(walk.mark) >= AheadRange)
    {
        walk.mark = own;
        walk.markedAt = stamp(now);
    }
    else if (isReached(now, walk.markedAt + StuckTime))
    {
        return fail(bot, walk, now);
    }

    if (walk.leg >= walk.legs.size())
        return walkToward(bot, target, moveId) ? WalkStep::Busy : WalkStep::NoRoad;

    const RouteLeg leg = walk.legs[walk.leg];
    if (leg.kind == RouteKind::Step && own.getExactDist(leg.to) < EdgeReached)
    {
        // over the kerb, if it is one
        if (!bot.IsWithinLOS(LocationVector(leg.exit.x, leg.exit.y, leg.exit.z + 1.5f, 0.0f)))
            return fail(bot, walk, now);

        moveStraight(bot, leg.exit, moveId);
        ++walk.leg;
        return WalkStep::Busy;
    }

    return walkToward(bot, leg.to, moveId) ? WalkStep::Busy : WalkStep::NoRoad;
}

// One stretch of the way to a place. The path finder answers a place further than it can see
// with a straight line, so its corridor is asked for first and a place on it is the aim.
bool BotWalk::walkToward(Player& bot, LocationVector const& place, uint32_t moveId)
{
    LocationVector aim = place;
    if (flatDistance(bot.GetPosition(), place) > StretchLength / 2.0f)
    {
        PathGenerator path(&bot);
        path.setUseStraightPath(true);
        path.calculatePath(place.x, place.y, place.z, false);
        if ((path.getPathType() & (PATHFIND_NOPATH | PATHFIND_SHORTCUT)) != 0)
            return false;

        auto const& points = path.getPath();
        float walked = 0.0f;
        for (size_t i = 1; i < points.size(); ++i)
        {
            G3D::Vector3 const& from = points[i - 1];
            G3D::Vector3 const& to = points[i];
            const float length = (to - from).magnitude();
            if (walked + length < StretchLength)
            {
                walked += length;
                aim = LocationVector(to.x, to.y, to.z, 0.0f);
                continue;
            }

            // a corner near the end of the stretch will do, in the middle of a line the ground decides
            if (walked < StretchLength / 2.0f)
            {
                const G3D::Vector3 middle = from + (to - from) * ((StretchLength - walked) / length);
                const float ground = bot.getMapHeight(LocationVector(middle.x, middle.y, middle.z + GateHeight, 0.0f));
                aim = LocationVector(middle.x, middle.y, ground > -5000.0f ? ground : middle.z, 0.0f);
            }
            break;
        }
    }

    bot.getMovementManager()->movePoint(moveId, aim.x, aim.y, aim.z, true);
    return true;
}

WalkStep BotWalk::rideStep(Player& bot, WalkState& walk, RouteLeg const& leg, uint32_t moveId, uint32_t now)
{
    RouteElevator const* elevator = sBotRoutes.getElevator(leg.elevator);
    TransportAnimation const* animation = elevator != nullptr ? sTransportHandler.getTransportAnimInfo(elevator->entry) : nullptr;
    if (animation == nullptr)
        return fail(bot, walk, now);

    const bool goesUp = std::fabs(leg.to.z - elevator->low.z) < std::fabs(leg.to.z - elevator->high.z);
    LocationVector const& from = goesUp ? elevator->low : elevator->high;
    LocationVector const& to = goesUp ? elevator->high : elevator->low;
    const auto heightAt = [elevator, animation](uint32_t time) { return elevator->baseHeight + platformOffset(*animation, time); };

    if (walk.ride == RideStage::None && (walk.rideAt == 0 || isReached(now, walk.rideAt + RideLimit)))
        walk.rideAt = stamp(now);

    // pushed off the platform, or the platform never came
    const bool isOff = walk.ride != RideStage::None && walk.ride != RideStage::Boarding && flatDistance(bot.GetPosition(), from) > PlatformRange;
    if (isOff || isReached(now, walk.rideAt + RideLimit - 1000))
    {
        walk.rideAt = 0;
        walk.ride = RideStage::None;
        return fail(bot, walk, now);
    }

    // (the time at an elevator is no time in which it does not get ahead)
    walk.mark = bot.GetPosition();
    walk.markedAt = stamp(now);

    switch (walk.ride)
    {
        case RideStage::None:
        {
            if (std::fabs(heightAt(now) - from.z) > PlatformOff || std::fabs(heightAt(now + BoardTime) - from.z) > PlatformOff)
                break;

            moveStraight(bot, from, moveId);
            walk.ride = RideStage::Boarding;
            break;
        }
        case RideStage::Boarding:
        {
            walk.ride = RideStage::Waiting;
            break;
        }
        case RideStage::Waiting:
        {
            // it goes with the platform from the moment it leaves to the moment it is there
            if (std::fabs(heightAt(now + 300) - from.z) <= PlatformOff && std::fabs(heightAt(now) - from.z) <= PlatformOff)
                break;

            uint32_t rideTime = 500;
            while (rideTime < animation->TotalTime && std::fabs(heightAt(now + rideTime) - to.z) > PlatformOff)
                rideTime += 100;

            moveStraight(bot, to, moveId, std::fabs(to.z - bot.GetPositionZ()) * 1000.0f / static_cast<float>(rideTime));
            walk.ride = RideStage::Moving;
            break;
        }
        case RideStage::Moving:
        {
            // the order to ride was broken off
            if (std::fabs(bot.GetPositionZ() - to.z) > 3.0f)
            {
                walk.ride = RideStage::Waiting;
                break;
            }

            moveStraight(bot, leg.exit, moveId);
            walk.ride = RideStage::None;
            walk.rideAt = 0;
            ++walk.leg;
            ++m_rides;
            break;
        }
        default:
            break;
    }

    return WalkStep::Busy;
}

WalkTotals BotWalk::getTotals() const
{
    WalkTotals totals;
    totals.routes = m_routes.load();
    totals.noWay = m_noWay.load();
    totals.rides = m_rides.load();
    totals.stuck = m_stuck.load();
    totals.givenUp = m_givenUp.load();
    return totals;
}
