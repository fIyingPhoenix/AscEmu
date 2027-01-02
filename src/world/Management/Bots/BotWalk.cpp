/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotWalk.hpp"
#include "BotSwim.hpp"

#include "Logging/Logger.hpp"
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
    constexpr float OpenStep = 35.0f;           // ... where the server has no navigation tiles at all
    constexpr float OpenHeight = 30.0f;         // yards the ground may rise or fall on it

    constexpr uint32_t PauseTime = 5000;        // ms without a look after which a walk was interrupted
    constexpr uint32_t UnknownTime = 10000;     // ms until the way is looked for again, when the bot stood on no ground
    constexpr uint32_t OrderPause = 1500;       // ms until the next try to move, when there was no path

    constexpr uint8_t ShortRecoveries = 3;      // tries for a short walk: 25 seconds without getting nearer
    constexpr uint32_t ShortClosed = 60000;     // ms until it is tried again
    constexpr float ShortStraight = 30.0f;      // yards it goes straight to what it sees, without a path
    constexpr float GoalStep = 1.5f;            // yards from which the goal of a short walk has moved
    constexpr uint32_t SideTime = 900;          // ms for a step to the side

    constexpr float SideStep = 5.0f;            // yards to the side, when it does not get ahead
    constexpr float SideHeight = 3.0f;
    constexpr uint32_t RetreatTime = 8000;      // ms for the way back to where it last got ahead
    constexpr float RetreatReached = 4.0f;
    constexpr size_t MaxAvoided = 4;
    constexpr float AvoidRange = 60.0f;         // yards to a gate that can be the reason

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

    float distanceTo(LocationVector const& own, NavPoint const& place)
    {
        return own.getExactDist(LocationVector(place.x, place.y, place.z, 0.0f));
    }

    NavPoint pointOf(LocationVector const& place)
    {
        return { place.x, place.y, place.z };
    }

    WatchRules rulesOf()
    {
        WatchRules rules;
        rules.steerAfter = worldConfig.bots.walkSteerAfter;
        rules.replanAfter = worldConfig.bots.walkReplanAfter;
        rules.avoidAfter = worldConfig.bots.walkAvoidAfter;
        rules.retreatAfter = worldConfig.bots.walkRetreatAfter;
        rules.maxRecoveries = static_cast<uint8_t>(worldConfig.bots.walkMaxRecoveries);
        return rules;
    }

    float remainingOf(WalkState const& walk, LocationVector const& own)
    {
        if (walk.isOnRoad && walk.leg < walk.legs.size())
            return own.getExactDist(walk.legs[walk.leg].to) + walk.lengths[walk.leg];

        return own.getExactDist(walk.target);
    }

    /// it cannot walk, that is no fault of the way
    bool isHeld(Player const& bot)
    {
        return bot.hasUnitStateFlag(UNIT_STATE_ROOTED | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING);
    }

    /// One step to the side of the way to a place, where the ground is even.
    void stepAside(Player& bot, LocationVector const& ahead, float length, uint32_t moveId)
    {
        const LocationVector own = bot.GetPosition();
        const float direction = std::atan2(ahead.y - own.y, ahead.x - own.x);
        const float first = Util::getRandomUInt(1) == 0 ? 1.2f : -1.2f;
        for (const float turn : { first, -first })
        {
            LocationVector side(own.x + std::cos(direction + turn) * length, own.y + std::sin(direction + turn) * length, own.z + SideHeight, 0.0f);
            const float ground = bot.getMapHeight(side);
            if (std::fabs(ground - own.z) > SideHeight)
                continue;

            side.z = ground;
            if (bot.IsWithinLOS(LocationVector(side.x, side.y, side.z + 1.5f, 0.0f)) && BotWalk::walkToward(bot, side, moveId))
                return;
        }
    }

    /// One look whether the bot gets ahead. After a fight or a rest that time does not count.
    WalkAdvice look(Player& bot, WalkState& walk, uint32_t now)
    {
        const LocationVector own = bot.GetPosition();
        const uint32_t passed = walk.watchedAt != 0 && !isHeld(bot) ? now - walk.watchedAt : 0;
        walk.watchedAt = stamp(now);
        walk.mark = own;
        return walk.watch.update(pointOf(own), remainingOf(walk, own), passed < PauseTime ? passed : 0, rulesOf());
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
    sBotRoutes.start(worldConfig.server.dataDir + "mmaps/", std::move(maps), std::move(elevators), worldConfig.bots.roadThreads);
}

void BotWalk::shutdown()
{
    sBotRoutes.stop();
}

void BotWalk::keep(Player& bot, WalkState& walk)
{
    if (!walk.isPlanned)
        return;

    // (a cast, a search, an elevator and the way back are no walk to the goal)
    const uint32_t now = Util::getMSTime();
    if (bot.isCastingSpell() || walk.search != nullptr || walk.isSearchNew || walk.ride != RideStage::None || walk.retreatUntil != 0)
    {
        walk.watchedAt = stamp(now);
        return;
    }

    walk.advice = std::max(walk.advice, look(bot, walk, now));
}

bool BotWalk::isClosed(WalkState const& walk, uint32_t mapId, LocationVector const& place)
{
    return walk.failed.isClosed(mapId, pointOf(place), Util::getMSTime());
}

float BotWalk::getRemaining(Player const& bot, WalkState const& walk, LocationVector const& target)
{
    const LocationVector own = bot.GetPosition();
    const bool isSameGoal = walk.isPlanned && walk.mapId == bot.GetMapId() && flatDistance(walk.goal, target) <= GoalMoved;
    return isSameGoal ? remainingOf(walk, own) : own.getExactDist(target);
}

std::string_view BotWalk::nameOf(WalkFailure failure)
{
    switch (failure)
    {
        case WalkFailure::NoRoute:
            return "no way on foot";
        case WalkFailure::Standing:
            return "did not move";
        case WalkFailure::Circling:
            return "walked around at the same places";
        case WalkFailure::TooLong:
            return "took too long";
        default:
            return "none";
    }
}

void BotWalk::arrive(Player& bot, WalkState& walk, LocationVector const& target)
{
    walk.failed.remove(bot.GetMapId(), pointOf(target));
    if (!walk.hasGoal || walk.mapId != bot.GetMapId() || flatDistance(walk.goal, target) > GoalMoved)
        return;

    ++m_arrived;
    m_expectedSeconds += walk.expectedTime / 1000;
    m_actualSeconds += (Util::getMSTime() - walk.startedAt) / 1000;
    walk.hasGoal = false;
    walk.isPlanned = false;
}

// Asks for the way from where the bot stands. The answer comes from another thread, settle()
// takes it.
void BotWalk::plan(Player& bot, WalkState& walk, bool isNew, uint32_t now)
{
    // (asked again before the first answer came: it is still a new goal)
    walk.isSearchNew = isNew || (walk.search != nullptr && walk.isSearchNew);
    walk.leg = 0;
    walk.ride = RideStage::None;
    walk.isPlanned = true;
    walk.isOnRoad = false;
    walk.replanAt = 0;
    walk.orderAt = 0;
    walk.retreatUntil = 0;
    walk.advice = WalkAdvice::GoOn;
    walk.legs.clear();
    walk.lengths.clear();
    walk.mark = bot.GetPosition();
    walk.watchedAt = stamp(now);

    walk.search.reset();
    if (worldConfig.bots.roads && sBotRoutes.isReady())
        walk.search = sBotRoutes.search(walk.mapId, walk.mark, walk.target, walk.avoided);
}

// Busy: the way is known, or nothing is known about the ground and the bot walks straight on.
WalkStep BotWalk::settle(Player& bot, WalkState& walk, uint32_t now)
{
    RoadReach reach = RoadReach::Unknown;
    if (walk.search != nullptr)
    {
        reach = walk.search->reach;
        walk.legs = walk.search->legs;

        const uint64_t took = walk.search->microseconds;
        walk.search.reset();
        ++m_searches;
        m_planMicroseconds += took;
        uint64_t slowest = m_slowestPlan.load();
        while (took > slowest && !m_slowestPlan.compare_exchange_weak(slowest, took))
        {
        }
    }

    if (reach == RoadReach::No)
    {
        ++m_noWay;
        return close(bot, walk, WalkFailure::NoRoute, now);
    }

    if (reach == RoadReach::Yes)
    {
        ++m_routes;
        walk.isOnRoad = true;
        walk.lengths.resize(walk.legs.size());
        float length = 0.0f;
        LocationVector next = walk.target;
        for (size_t i = walk.legs.size(); i-- > 0;)
        {
            length += walk.legs[i].exit.getExactDist(next);
            walk.lengths[i] = length;
            length += walk.legs[i].to.getExactDist(walk.legs[i].exit);
            next = walk.legs[i].to;
        }
    }
    else
    {
        // (not on any ground: that may be another place in a moment)
        walk.legs.clear();
        walk.replanAt = stamp(now + UnknownTime);
    }

    const float remaining = remainingOf(walk, bot.GetPosition());
    if (walk.isSearchNew)
    {
        TravelClock clock;
        clock.walkSpeed = bot.getSpeedRate(TYPE_RUN, true);
        walk.expectedTime = clock.walkTime(remaining);
        walk.watch.start(remaining, walk.expectedTime);
        walk.isSearchNew = false;
    }
    else
    {
        walk.watch.restart(remaining);
    }
    return WalkStep::Busy;
}

void BotWalk::begin(Player& bot, WalkState& walk, uint32_t now)
{
    ++m_walks;
    walk.hasGoal = true;
    walk.mapId = bot.GetMapId();
    walk.goal = walk.target;
    walk.avoided.clear();
    walk.rideAt = 0;
    walk.startedAt = now;
    plan(bot, walk, true, now);
}

WalkStep BotWalk::close(Player& bot, WalkState& walk, WalkFailure failure, uint32_t now)
{
    switch (failure)
    {
        case WalkFailure::Standing:
            ++m_standing;
            break;
        case WalkFailure::Circling:
            ++m_circling;
            break;
        case WalkFailure::TooLong:
            ++m_tooLong;
            break;
        default:
            break;
    }

    const uint32_t pause = walk.failed.add(walk.mapId, pointOf(walk.goal), failure, now);
    sLogger.debug("TestBots : {} gives up the way to {:.0f} {:.0f} {:.0f} on map {} for {} s: {}", bot.getName(), walk.goal.x, walk.goal.y, walk.goal.z, walk.mapId, pause / 1000, nameOf(failure));

    walk.hasGoal = false;
    walk.isPlanned = false;
    walk.search.reset();
    walk.isSearchNew = false;
    walk.retreatUntil = 0;
    walk.ride = RideStage::None;
    walk.avoided.clear();
    return WalkStep::Blocked;
}

// The way ends here: an elevator that does not come, a step something stands in.
WalkStep BotWalk::fail(Player& bot, WalkState& walk, uint32_t moveId, uint32_t now)
{
    return follow(bot, walk, walk.watch.fail(rulesOf()), moveId, now);
}

// What a bot does that does not get ahead.
WalkStep BotWalk::follow(Player& bot, WalkState& walk, WalkAdvice advice, uint32_t moveId, uint32_t now)
{
    const LocationVector own = bot.GetPosition();
    const bool hasLeg = walk.leg < walk.legs.size();

    switch (advice)
    {
        case WalkAdvice::Steer:
        {
            ++m_steered;
            LocationVector const& ahead = hasLeg ? walk.legs[walk.leg].to : walk.target;
            stepAside(bot, ahead, SideStep, moveId);
            return WalkStep::Busy;
        }
        case WalkAdvice::Avoid:
        {
            ++m_avoided;
            if (hasLeg && walk.legs[walk.leg].kind == RouteKind::Step && own.getExactDist(walk.legs[walk.leg].to) < GateReached)
                sBotRoutes.blockStep(walk.mapId, walk.legs[walk.leg].to);
            else if (hasLeg && own.getExactDist(walk.legs[walk.leg].to) < AvoidRange)
                walk.avoided.push_back(walk.legs[walk.leg].to);

            if (walk.avoided.size() > MaxAvoided)
                walk.avoided.erase(walk.avoided.begin());
            break;
        }
        case WalkAdvice::Replan:
        {
            ++m_replanned;
            break;
        }
        case WalkAdvice::Retreat:
        {
            ++m_retreated;
            NavPoint const& safe = walk.watch.getSafePlace();
            walk.retreatUntil = stamp(now + RetreatTime);
            walkToward(bot, LocationVector(safe.x, safe.y, safe.z, 0.0f), moveId);
            return WalkStep::Busy;
        }
        case WalkAdvice::GiveUp:
            return close(bot, walk, walk.watch.getFailure(), now);
        default:
            return WalkStep::Busy;
    }

    plan(bot, walk, false, now);
    return WalkStep::Busy;
}

WalkStep BotWalk::step(Player& bot, WalkState& walk, LocationVector const& target, uint32_t moveId)
{
    const uint32_t now = Util::getMSTime();
    const LocationVector own = bot.GetPosition();

    // a place that was given up stays given up for a while
    if (walk.failed.isClosed(bot.GetMapId(), pointOf(target), now))
        return WalkStep::Blocked;

    const bool isSameGoal = walk.hasGoal && walk.mapId == bot.GetMapId() && flatDistance(walk.goal, target) <= GoalMoved && std::fabs(walk.goal.z - target.z) <= GoalMoved;
    walk.target = target;

    bool isAsked = !isSameGoal;
    if (!isSameGoal)
    {
        begin(bot, walk, now);
    }
    else
    {
        // After a fight it may stand somewhere else, or something has put it somewhere else on the
        // map: the way begins there. What was tried for this goal stays counted.
        const bool isPaused = walk.watchedAt == 0 || isReached(now, walk.watchedAt + PauseTime);
        const bool isMoved = flatDistance(own, walk.mark) > StretchLength * 2.0f;
        const bool isBack = walk.retreatUntil != 0 && (isReached(now, walk.retreatUntil) || distanceTo(own, walk.watch.getSafePlace()) < RetreatReached);
        if (walk.retreatUntil != 0 && !isBack && !isPaused && !isMoved)
        {
            walk.watchedAt = stamp(now);
            NavPoint const& safe = walk.watch.getSafePlace();
            walkToward(bot, LocationVector(safe.x, safe.y, safe.z, 0.0f), moveId);
            return WalkStep::Busy;
        }

        if (!walk.isPlanned || isPaused || isMoved || isBack || (walk.replanAt != 0 && isReached(now, walk.replanAt)))
        {
            plan(bot, walk, false, now);
            isAsked = true;
        }
    }

    // The answer comes in a moment, the bot stands for it. Without the roads it goes on at once.
    if (walk.search != nullptr && !walk.search->isDone.load(std::memory_order_acquire))
    {
        walk.watchedAt = stamp(now);
        return WalkStep::Busy;
    }
    if ((walk.search != nullptr || isAsked) && settle(bot, walk, now) == WalkStep::Blocked)
        return WalkStep::Blocked;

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

    const WalkAdvice advice = std::max(walk.advice, look(bot, walk, now));
    walk.advice = WalkAdvice::GoOn;
    if (advice != WalkAdvice::GoOn)
        return follow(bot, walk, advice, moveId, now);

    if (walk.orderAt != 0 && !isReached(now, walk.orderAt))
        return WalkStep::Busy;

    walk.orderAt = 0;

    bool isOnTheWay = false;
    if (walk.leg >= walk.legs.size())
    {
        isOnTheWay = walkToward(bot, target, moveId);
    }
    else
    {
        const RouteLeg leg = walk.legs[walk.leg];
        if (leg.kind == RouteKind::Step && own.getExactDist(leg.to) < EdgeReached)
        {
            // over the kerb, if it is one
            if (!bot.IsWithinLOS(LocationVector(leg.exit.x, leg.exit.y, leg.exit.z + 1.5f, 0.0f)))
                return fail(bot, walk, moveId, now);

            moveStraight(bot, leg.exit, moveId);
            ++walk.leg;
            return WalkStep::Busy;
        }

        isOnTheWay = walkToward(bot, leg.to, moveId);
    }

    // No path from here: it stands, and the watch sees that it does. Not straight on, that
    // would lead through what the path finder goes around.
    if (!isOnTheWay)
        walk.orderAt = stamp(now + OrderPause);

    return WalkStep::Busy;
}

// One stretch of the way to a place. The path finder answers a place further than it can see
// with a straight line, so its corridor is asked for first and a place on it is the aim.
bool BotWalk::walkToward(Player& bot, LocationVector const& place, uint32_t moveId)
{
    const LocationVector own = bot.GetPosition();
    LocationVector aim = place;

    // (around what stands in the water, and not along the bottom)
    if (BotSwim::isSwimming(bot))
        return BotSwim::swimToward(bot, place, moveId);

    // No navigation tiles on this server: a short step over the ground, as far as it is none
    // of a cliff
    if (!worldConfig.terrainCollision.isPathfindingEnabled)
    {
        const float distance = flatDistance(own, place);
        if (distance > OpenStep)
        {
            aim.x = own.x + (place.x - own.x) / distance * OpenStep;
            aim.y = own.y + (place.y - own.y) / distance * OpenStep;
            aim.z = bot.getMapHeight(LocationVector(aim.x, aim.y, own.z + GateHeight, 0.0f));
            if (std::fabs(aim.z - own.z) > OpenHeight)
                return false;
        }

        bot.getMovementManager()->movePoint(moveId, aim.x, aim.y, aim.z, true);
        return true;
    }

    if (flatDistance(own, place) > StretchLength / 2.0f)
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
                if (ground <= -5000.0f && !bot.isInWater())
                    return false;

                aim = LocationVector(middle.x, middle.y, ground > -5000.0f ? ground : middle.z, 0.0f);
            }
            break;
        }
    }

    // The core walks straight on where its path finder has no answer. Through shallow water
    // that is fine as long as nothing stands in it, everywhere else it leads through walls.
    PathGenerator path(&bot);
    path.calculatePath(aim.x, aim.y, aim.z, false);
    const uint32_t type = path.getPathType();
    if ((type & (PATHFIND_NOPATH | PATHFIND_SHORTCUT)) != 0 || ((type & PATHFIND_NOT_USING_PATH) != 0 && (!bot.isInWater() || !BotSwim::isWayClear(bot, aim))))
        return false;

    bot.getMovementManager()->movePoint(moveId, aim.x, aim.y, aim.z, true);
    return true;
}

WalkStep BotWalk::rideStep(Player& bot, WalkState& walk, RouteLeg const& leg, uint32_t moveId, uint32_t now)
{
    RouteElevator const* elevator = sBotRoutes.getElevator(leg.elevator);
    TransportAnimation const* animation = elevator != nullptr ? sTransportHandler.getTransportAnimInfo(elevator->entry) : nullptr;
    if (animation == nullptr)
        return fail(bot, walk, moveId, now);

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
        return fail(bot, walk, moveId, now);
    }

    // (the time at an elevator is no time in which it does not get ahead)
    walk.mark = bot.GetPosition();
    walk.watchedAt = stamp(now);
    walk.advice = WalkAdvice::GoOn;
    walk.watch.skip(pointOf(walk.mark));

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

uint64_t BotWalk::keyOf(LocationVector const& place)
{
    // (no guid has all of its upper bits set)
    const auto part = [](float value) { return static_cast<uint64_t>(static_cast<uint32_t>(static_cast<int32_t>(value / 4.0f)) & 0x3FFF); };
    return uint64_t{ 0xFFFFF } << 44 | part(place.x) << 28 | part(place.y) << 14 | part(place.z);
}

bool BotWalk::isClosed(ShortWalk const& walk, uint64_t key)
{
    for (size_t i = 0; i < walk.closedKeys.size(); ++i)
    {
        if (walk.closedKeys[i] == key && walk.closedUntil[i] != 0 && !isReached(Util::getMSTime(), walk.closedUntil[i]))
            return true;
    }

    return false;
}

WalkStep BotWalk::approach(Player& bot, ShortWalk& walk, uint64_t key, LocationVector const& place, uint32_t moveId, bool mayOrder, LocationVector const* goal /*= nullptr*/)
{
    if (isClosed(walk, key))
        return WalkStep::Blocked;

    const uint32_t now = Util::getMSTime();
    const LocationVector own = bot.GetPosition();
    const float remaining = own.getExactDist(place);
    LocationVector const& anchor = goal != nullptr ? *goal : place;

    // something else, or it was busy with something else for a while
    if (walk.key != key || walk.lookedAt == 0 || isReached(now, walk.lookedAt + PauseTime))
    {
        walk.key = key;
        walk.goal = anchor;
        walk.advice = WalkAdvice::GoOn;
        walk.holdUntil = 0;
        walk.lookedAt = stamp(now);

        TravelClock clock;
        clock.walkSpeed = bot.getSpeedRate(TYPE_RUN, true);
        walk.watch.start(remaining, clock.walkTime(remaining));
    }
    else if (walk.goal.getExactDist(anchor) > GoalStep)
    {
        walk.goal = anchor;
        walk.watch.follow(pointOf(own), remaining);
    }

    WatchRules rules = rulesOf();
    rules.maxRecoveries = std::min(rules.maxRecoveries, ShortRecoveries);

    const uint32_t passed = now - walk.lookedAt;
    walk.lookedAt = stamp(now);
    walk.advice = std::max(walk.advice, walk.watch.update(pointOf(own), remaining, isHeld(bot) || bot.isCastingSpell() ? 0 : passed, rules));

    if (walk.advice == WalkAdvice::GiveUp)
    {
        ++m_shortClosed;
        walk.closedKeys[walk.nextClosed] = key;
        walk.closedUntil[walk.nextClosed] = stamp(now + ShortClosed);
        walk.nextClosed = static_cast<uint8_t>((walk.nextClosed + 1) % walk.closedKeys.size());
        walk.key = 0;
        return WalkStep::Blocked;
    }

    if (!mayOrder || isHeld(bot) || bot.isCastingSpell() || (walk.holdUntil != 0 && !isReached(now, walk.holdUntil)))
        return WalkStep::Busy;

    const WalkAdvice advice = walk.advice;
    walk.advice = WalkAdvice::GoOn;
    walk.holdUntil = 0;
    switch (advice)
    {
        case WalkAdvice::Steer:
        case WalkAdvice::Avoid:
        {
            ++m_steered;
            stepAside(bot, place, advice == WalkAdvice::Steer ? SideStep : SideStep * 2.0f, moveId);
            walk.holdUntil = stamp(now + (advice == WalkAdvice::Steer ? SideTime : SideTime * 2));
            return WalkStep::Busy;
        }
        case WalkAdvice::Retreat:
        {
            ++m_retreated;
            NavPoint const& safe = walk.watch.getSafePlace();
            walkToward(bot, LocationVector(safe.x, safe.y, safe.z, 0.0f), moveId);
            walk.holdUntil = stamp(now + RetreatTime / 2);
            return WalkStep::Busy;
        }
        default:
            break;
    }

    // No path, but it sees it at its own height: a map without navigation tiles, or a hole in
    // them. Everything else waits for the watch.
    if (!walkToward(bot, place, moveId) && remaining < ShortStraight && std::fabs(own.z - place.z) < GateHeight / 2.0f
        && bot.IsWithinLOS(LocationVector(place.x, place.y, place.z + 1.5f, 0.0f)))
    {
        moveStraight(bot, place, moveId);
    }

    return WalkStep::Busy;
}

WalkTotals BotWalk::getTotals() const
{
    WalkTotals totals;
    totals.routes = m_routes.load();
    totals.noWay = m_noWay.load();
    totals.rides = m_rides.load();
    totals.walks = m_walks.load();
    totals.arrived = m_arrived.load();
    totals.steered = m_steered.load();
    totals.replanned = m_replanned.load();
    totals.avoided = m_avoided.load();
    totals.retreated = m_retreated.load();
    totals.standing = m_standing.load();
    totals.circling = m_circling.load();
    totals.tooLong = m_tooLong.load();
    totals.shortClosed = m_shortClosed.load();
    totals.expectedSeconds = m_expectedSeconds.load();
    totals.actualSeconds = m_actualSeconds.load();
    totals.searches = m_searches.load();
    totals.planMicroseconds = m_planMicroseconds.load();
    totals.slowestPlan = m_slowestPlan.load();
    return totals;
}
