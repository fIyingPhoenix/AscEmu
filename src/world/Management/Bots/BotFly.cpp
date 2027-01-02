/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotFly.hpp"
#include "BotMgr.hpp"
#include "BotNavigation.hpp"

#include "Map/Area/AreaStorage.hpp"
#include "Map/Management/TerrainMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Movement/Spline/MoveSplineInit.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Bots;

namespace
{
    constexpr uint32_t MoveIdFly = 0xB07D;
    constexpr float NoGround = -5000.0f;
    constexpr float SampleStep = 15.0f;         // yards between two looks at the ground ahead
    constexpr float SightAhead = 240.0f;        // yards it looks ahead
    constexpr float LegLength = 120.0f;         // yards of one order
    constexpr float NextLeg = 25.0f;            // yards from the end of it at which the next one is given
    constexpr float Clearance = 30.0f;          // yards above what is below it
    constexpr float AboveReach = 200.0f;        // a roof or a bridge this much above it is still seen
    constexpr float LandingNear = 6.0f;
    constexpr float LandingLook = 150.0f;       // yards from the goal at which it picks the ground to land on
    constexpr float LandingHeight = 20.0f;      // ... which may be that much above or below the goal
    constexpr float MinWay = 120.0f;            // yards below which it does not think about it
    constexpr float GoalMoved = 20.0f;
    constexpr float SafeStep = 2.0f;            // yards it may hang above the ground
    constexpr uint32_t DecideTime = 10000;      // ms one decision holds
    constexpr uint32_t WaitLimit = 10000;       // ms it waits in the air for the ground ahead to be loaded
    constexpr uint32_t ClosedTime = 300000;     // ms on the ground after a flight that did not get there
    constexpr uint8_t MaxBlocked = 4;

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

    /// The level of the water above the ground at a place, without water the ground itself.
    /// (the level alone is no answer: a tile without water has one as well)
    float waterOver(Player& bot, float x, float y, float ground)
    {
        LiquidData data{};
        const ZLiquidStatus status = bot.getWorldMap()->getLiquidStatus(bot.GetPhase(), LocationVector(x, y, ground, 0.0f), MAP_ALL_LIQUIDS, &data, bot.getCollisionHeight());
        return status == LIQUID_MAP_NO_WATER ? ground : std::max(ground, data.level);
    }

    /// The highest thing at a place: the ground, a roof, the water. Below NoGround: not loaded.
    float surfaceAt(Player& bot, float x, float y, float height)
    {
        WorldMap* map = bot.getWorldMap();
        const float terrain = map->getGridHeight(x, y);
        if (terrain <= NoGround)
            return terrain;

        const float top = std::max(terrain, height) + AboveReach;
        const float surface = std::max(terrain, map->getHeight(bot.GetPhase(), LocationVector(x, y, top, 0.0f), true, AboveReach * 3.0f));
        return waterOver(bot, x, y, surface);
    }

    bool isForbidden(Player& bot, LocationVector const& place)
    {
        auto const* area = MapManagement::AreaManagement::AreaStorage::getExactArea(bot.getWorldMap(), place, bot.GetPhase());
        return area != nullptr && (area->flags & MapManagement::AreaManagement::AREA_FLAG_NO_FLY_ZONE) != 0;
    }

    bool isClear(Player& bot, LocationVector const& from, LocationVector const& to)
    {
        return bot.getWorldMap()->isInLineOfSight(LocationVector(from.x, from.y, from.z + 2.0f, 0.0f), LocationVector(to.x, to.y, to.z + 2.0f, 0.0f), bot.GetPhase(), LINEOFSIGHT_ALL_CHECKS);
    }

    /// Ground under the open sky. Its height goes to `place`.
    bool isLandingGround(Player& bot, LocationVector& place, float goalHeight)
    {
        const float ground = surfaceAt(bot, place.x, place.y, goalHeight);
        if (ground <= NoGround || std::fabs(ground - goalHeight) > LandingHeight)
            return false;

        // (on a roof there is no way down: on the terrain, or on what the goal itself is on)
        if (ground - bot.getWorldMap()->getGridHeight(place.x, place.y) > SafeStep && std::fabs(ground - goalHeight) > SafeStep * 2.0f)
            return false;

        place.z = ground;
        return !bot.getWorldMap()->isInWater(bot.GetPhase(), LocationVector(place.x, place.y, ground - 1.0f, 0.0f))
            && MapManagement::AreaManagement::AreaStorage::IsOutdoor(bot.GetMapId(), place.x, place.y, ground + 1.0f)
            && !isForbidden(bot, place)
            && isClear(bot, place, LocationVector(place.x, place.y, ground + Clearance, 0.0f));
    }

    /// The goal itself or the nearest good ground around it.
    bool findLanding(Player& bot, LocationVector const& goal, LocationVector& landing)
    {
        landing = goal;
        if (isLandingGround(bot, landing, goal.z))
            return true;

        for (float range = 10.0f; range <= 60.0f; range += 10.0f)
        {
            for (uint32_t i = 0; i < 8; ++i)
            {
                const float angle = static_cast<float>(i) * 0.7853982f;
                landing = LocationVector(goal.x + std::cos(angle) * range, goal.y + std::sin(angle) * range, goal.z, 0.0f);
                if (isLandingGround(bot, landing, goal.z))
                    return true;
            }
        }
        return false;
    }

    void moveTo(Player& bot, FlyState& fly, LocationVector const& place)
    {
        fly.legEnd = place;
        bot.getMovementManager()->movePoint(MoveIdFly, place.x, place.y, place.z, false);
    }

    /// On the ground again. Nothing of the last flight is left but when the next one may be.
    void reset(Player& bot, FlyState& fly)
    {
        const uint32_t closedUntil = fly.closedUntil;
        fly = FlyState{};
        fly.closedUntil = closedUntil;
        fly.isGroundChecked = true;
        bot.removeUnitMovementFlag(MOVEFLAG_FLYING);
        bot.removeUnitMovementFlag(MOVEFLAG_FALLING);
    }
}

BotFly& BotFly::getInstance()
{
    static BotFly mInstance;
    return mInstance;
}

bool BotFly::canFly(Player& bot, BotState const& state)
{
    return worldConfig.bots.flyingMounts && worldConfig.bots.mounted && state.upkeep.flySpell != 0
        && worldConfig.terrainCollision.isCollisionEnabled && bot.isAlive() && !bot.isInCombat() && bot.GetTransport() == nullptr
        && !BotSwim::isSwimming(bot) && bot.isOutdoors() && bot.canUseFlyingMountHere()
        && BotUpkeep::isFlyingHere(bot, state.upkeep);
}

bool BotFly::isWorthIt(Player& bot, BotState& state, LocationVector const& goal) const
{
    FlyState& fly = state.fly;
    const uint32_t now = Util::getMSTime();
    if (fly.decidedAt != 0 && !isReached(now, fly.decidedAt + DecideTime) && flatDistance(fly.decidedGoal, goal) <= GoalMoved)
        return fly.isWorthIt;

    fly.decidedAt = stamp(now);
    fly.decidedGoal = goal;
    fly.isWorthIt = false;

    const LocationVector own = bot.GetPosition();
    const float flat = flatDistance(own, goal);
    if (flat < MinWay || (fly.closedUntil != 0 && !isReached(now, fly.closedUntil)) || !canFly(bot, state))
        return false;

    // (a bot that sits on a mount already gets off it first, that takes no time)
    const TravelClock ground = sBotMgr.getClock(bot, state);
    FlyClock air;
    air.speed = bot.getSpeedRate(TYPE_FLY, false) * (1.0f + static_cast<float>(state.upkeep.flySpeed) / 100.0f);
    air.mountTime = state.upkeep.flyCastTime;
    air.minGain = worldConfig.bots.mountMinGain;
    if (!air.isFaster(ground.travelTime(BotWalk::getRemaining(bot, state.walk, goal)), flat, Clearance))
        return false;

    // room above it to take off
    fly.isWorthIt = isClear(bot, own, LocationVector(own.x, own.y, own.z + Clearance, 0.0f));
    return fly.isWorthIt;
}

bool BotFly::begin(Player& bot, BotState& state, LocationVector const& goal)
{
    FlyState& fly = state.fly;
    if (isInAir(fly))
        return true;

    if (!isWorthIt(bot, state, goal))
    {
        fly.stage = FlyStage::None;
        return false;
    }

    const uint32_t now = Util::getMSTime();
    if (sBotUpkeep.mountFlying(bot, state) != MountStep::Sits)
    {
        // (the cast does not work here: on foot, and not again in a moment)
        if (!bot.isCastingSpell())
        {
            fly.stage = FlyStage::None;
            fly.isWorthIt = false;
            fly.closedUntil = stamp(now + ClosedTime / 5);
            return false;
        }

        fly.stage = FlyStage::Mounting;
        return true;
    }

    if (!canFly(bot, state))
    {
        fly.stage = FlyStage::None;
        fly.decidedAt = 0;
        return false;
    }

    ++m_flights;
    const LocationVector own = bot.GetPosition();
    fly.stage = FlyStage::Flying;
    fly.mapId = bot.GetMapId();
    fly.goal = goal;
    fly.landing = goal;
    fly.hasLanding = false;
    fly.waitSince = 0;
    fly.blocked = 0;

    const float speed = std::max(bot.getSpeedRate(TYPE_FLY, true), 1.0f);
    fly.until = stamp(now + static_cast<uint32_t>((flatDistance(own, goal) + Clearance * 2.0f) / speed * 1000.0f) * 3 + 60000);

    bot.addUnitMovementFlag(MOVEFLAG_FLYING);
    moveTo(bot, fly, LocationVector(own.x, own.y, own.z + Clearance, 0.0f));
    return true;
}

// The next piece of the way through the air.
void BotFly::flyOn(Player& bot, FlyState& fly, uint32_t now) const
{
    const LocationVector own = bot.GetPosition();
    if (!fly.hasLanding && flatDistance(own, fly.goal) < LandingLook && bot.getWorldMap()->getGridHeight(fly.goal.x, fly.goal.y) > NoGround)
    {
        // no open ground there: as near as it gets, and the rest on foot
        if (!findLanding(bot, fly.goal, fly.landing))
        {
            land(bot, fly, now, true);
            return;
        }
        fly.hasLanding = true;
    }

    const float left = flatDistance(own, fly.landing);
    if (left < LandingNear)
    {
        land(bot, fly, now, false);
        return;
    }

    thread_local std::vector<float> s_surface;
    s_surface.clear();
    const float dirX = (fly.landing.x - own.x) / left;
    const float dirY = (fly.landing.y - own.y) / left;
    const float step = std::min(SampleStep, left);
    bool isZoneEnd = false;
    for (float way = 0.0f; way <= std::min(left, SightAhead) + 0.1f; way += step)
    {
        const float x = own.x + dirX * way;
        const float y = own.y + dirY * way;
        const float surface = surfaceAt(bot, x, y, own.z);
        if (surface <= NoGround)
            break;

        if (isForbidden(bot, LocationVector(x, y, std::max(own.z, surface + Clearance), 0.0f)))
        {
            isZoneEnd = true;
            break;
        }
        s_surface.push_back(surface);
    }

    const FlyLeg leg = chooseLeg(own.z, s_surface, step, Clearance, LegLength);
    if (!leg.isRise && leg.length < 1.0f)
    {
        // it may not go on by air
        if (isZoneEnd)
        {
            land(bot, fly, now, true);
            return;
        }

        // the ground ahead is loaded when it comes near: it waits for it
        if (fly.waitSince == 0)
            fly.waitSince = stamp(now);
        else if (isReached(now, fly.waitSince + WaitLimit))
            land(bot, fly, now, true);
        return;
    }
    fly.waitSince = 0;

    LocationVector to(own.x + dirX * leg.length, own.y + dirY * leg.length, leg.height, 0.0f);
    if (!isClear(bot, own, to))
    {
        // over it, when there is room above
        const LocationVector above(own.x, own.y, own.z + Clearance, 0.0f);
        if (++fly.blocked > MaxBlocked || leg.isRise || !isClear(bot, own, above))
        {
            land(bot, fly, now, true);
            return;
        }
        to = above;
    }
    moveTo(bot, fly, to);
}

void BotFly::land(Player& bot, FlyState& fly, uint32_t now, bool isGivenUp) const
{
    LocationVector place = bot.GetPosition();
    if (isGivenUp)
        fly.closedUntil = stamp(now + ClosedTime);
    else
        place = fly.landing;

    const float ground = bot.getWorldMap()->getHeight(bot.GetPhase(), LocationVector(place.x, place.y, bot.GetPositionZ() + 1.0f, 0.0f), true, 1000.0f);
    if (ground <= NoGround)
        return;

    // (on the water: it swims from there)
    place.z = std::min(waterOver(bot, place.x, place.y, ground), std::max(ground, bot.GetPositionZ()));
    fly.stage = FlyStage::Landing;
    moveTo(bot, fly, place);
}

// Without its mount in the air.
void BotFly::fall(Player& bot, FlyState& fly)
{
    const LocationVector own = bot.GetPosition();
    bot.removeUnitMovementFlag(MOVEFLAG_FLYING);

    const float ground = bot.getWorldMap()->getHeight(bot.GetPhase(), LocationVector(own.x, own.y, own.z + 1.0f, 0.0f), true, 1000.0f);
    const float bottom = ground > NoGround ? std::min(waterOver(bot, own.x, own.y, ground), std::max(ground, own.z)) : own.z;
    if (own.z - bottom < SafeStep)
    {
        reset(bot, fly);
        return;
    }

    ++m_falls;
    fly.stage = FlyStage::Falling;
    fly.mapId = bot.GetMapId();
    fly.legEnd = LocationVector(own.x, own.y, bottom, 0.0f);

    // (into the water it does not hurt)
    bot.m_zAxisPosition = bottom > ground + SafeStep ? 0.0f : own.z;

    MovementMgr::MoveSplineInit init(&bot);
    init.MoveTo(own.x, own.y, bottom, false);
    init.SetFall();
    bot.getMovementManager()->launchMoveSpline(std::move(init), MoveIdFly);
}

bool BotFly::step(Player& bot, BotState& state)
{
    FlyState& fly = state.fly;
    if (!isInAir(fly))
    {
        // It logged out in the air, or the server was stopped. The mount is gone.
        if (!fly.isGroundChecked && worldConfig.terrainCollision.isCollisionEnabled && !bot.isOnTaxi() && bot.GetTransport() == nullptr && bot.isAlive())
        {
            fly.isGroundChecked = true;
            if (bot.getWorldMap()->getBaseMap() != nullptr && bot.getWorldMap()->getBaseMap()->isWorldMap() && !bot.IsFlying() && bot.movespline->Finalized())
            {
                fall(bot, fly);
                bot.m_zAxisPosition = 0.0f;     // nobody dies of a restart
                return isInAir(fly);
            }
        }
        return false;
    }

    // something has taken it away
    if (bot.GetMapId() != fly.mapId || bot.isOnTaxi() || bot.GetTransport() != nullptr)
    {
        reset(bot, fly);
        return false;
    }

    if (fly.stage == FlyStage::Falling)
    {
        if (!bot.movespline->Finalized() && bot.GetPositionZ() > fly.legEnd.z + 0.5f)
            return true;

        if (bot.m_zAxisPosition != 0.0f)
        {
            MovementInfo info = *bot.getMovementInfo();
            info.changePosition(fly.legEnd.x, fly.legEnd.y, fly.legEnd.z, bot.GetOrientation());
            bot.handleFall(info);
        }
        reset(bot, fly);
        return false;
    }

    if (!bot.isAlive() || !bot.isMounted() || !bot.hasUnitMovementFlag(MOVEFLAG_CAN_FLY))
    {
        fall(bot, fly);
        return isInAir(fly) && bot.isAlive();
    }

    const uint32_t now = Util::getMSTime();
    if (fly.stage == FlyStage::Landing)
    {
        if (bot.GetPosition().getExactDist(fly.legEnd) > SafeStep)
        {
            if (bot.movespline->Finalized())
                moveTo(bot, fly, fly.legEnd);
            return true;
        }

        ++m_landed;
        bot.stopMoving();
        reset(bot, fly);
        sBotMgr.setMounted(bot, state, false);
        return false;
    }

    if (fly.until != 0 && isReached(now, fly.until))
    {
        land(bot, fly, now, true);
        return true;
    }

    const LocationVector own = bot.GetPosition();
    if (bot.movespline->Finalized() || (flatDistance(own, fly.legEnd) < NextLeg && flatDistance(fly.legEnd, fly.landing) >= LandingNear && std::fabs(own.z - fly.legEnd.z) < SafeStep))
        flyOn(bot, fly, now);

    return true;
}

FlyTotals BotFly::getTotals() const
{
    FlyTotals totals;
    totals.flights = m_flights.load();
    totals.landed = m_landed.load();
    totals.falls = m_falls.load();
    return totals;
}
