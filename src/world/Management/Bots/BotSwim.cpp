/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotSwim.hpp"
#include "BotMgr.hpp"
#include "BotNavigation.hpp"

#include "Map/Management/TerrainMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

using namespace Bots;

namespace
{
    constexpr uint32_t MoveIdSurface = 0xB07C;
    constexpr float Stretch = 30.0f;            // yards of one order
    constexpr float SampleStep = 3.0f;          // yards between two looks at the ground below the way
    constexpr float FloatPart = 0.8f;           // of the height of its mouth that a swimmer has below the water
    constexpr float BankHeight = 2.0f;          // the highest bank it climbs out at
    constexpr float NoGround = -5000.0f;

    struct WaterPlace
    {
        bool isWater = false;
        bool isDeadly = false;      // lava or slime
        float level = 0.0f;
        float ground = 0.0f;
    };

    WaterPlace look(Player& bot, LocationVector const& place)
    {
        WaterPlace water;
        LiquidData data{};
        const ZLiquidStatus status = bot.getWorldMap()->getLiquidStatus(bot.GetPhase(), place, MAP_ALL_LIQUIDS, &data, bot.getCollisionHeight());
        water.ground = bot.getMapHeight(place);
        if (status == LIQUID_MAP_NO_WATER)
            return water;

        water.isWater = true;
        water.isDeadly = (data.type_flags & (MAP_LIQUID_TYPE_MAGMA | MAP_LIQUID_TYPE_SLIME)) != 0;
        water.level = data.level;
        return water;
    }

    float floatDepth(Player const& bot)
    {
        return std::max(bot.getNoseLevel(), 1.0f) * FloatPart;
    }

    bool isDeep(Player const& bot, WaterPlace const& water)
    {
        return water.isWater && (water.ground <= NoGround || water.level - water.ground > floatDepth(bot));
    }

    bool canSee(Player& bot, LocationVector const& from, LocationVector const& to)
    {
        return bot.getWorldMap()->isInLineOfSight(LocationVector(from.x, from.y, from.z + 1.0f, 0.0f), LocationVector(to.x, to.y, to.z + 1.0f, 0.0f), bot.GetPhase(), LINEOFSIGHT_ALL_CHECKS);
    }

    /// How far along a line the water is free, at most to its end. `end`: the place there.
    float freeWay(Player& bot, LocationVector const& from, LocationVector const& to, LocationVector& end)
    {
        WorldMap* map = bot.getWorldMap();
        const bool isAbove = from.z >= map->getGridHeight(from.x, from.y) - 1.0f;
        const float length = from.getExactDist(to);
        const auto steps = static_cast<uint32_t>(std::ceil(length / SampleStep));
        end = from;
        for (uint32_t i = 1; i <= steps; ++i)
        {
            const float part = static_cast<float>(i) / static_cast<float>(steps);
            LocationVector at(from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part, from.z + (to.z - from.z) * part, 0.0f);
            const WaterPlace water = look(bot, at);
            if (water.isDeadly)
                break;

            // (below the ground there is none to be found, that is no open water)
            if (isAbove && at.z < map->getGridHeight(at.x, at.y) - BankHeight)
                break;

            // out of the deep water: the bank is the end of it
            if (!isDeep(bot, water))
            {
                if (water.ground <= NoGround || std::fabs(water.ground - at.z) > BankHeight)
                    break;

                at.z = water.ground;
                if (canSee(bot, from, at))
                    end = at;
                break;
            }

            at.z = std::min(at.z, water.level - floatDepth(bot));
            if (water.ground > NoGround && at.z < water.ground)
                break;
            if (!canSee(bot, from, at))
                break;

            end = at;
        }
        return from.getExactDist(end);
    }
}

BotSwim& BotSwim::getInstance()
{
    static BotSwim mInstance;
    return mInstance;
}

bool BotSwim::isSwimming(Player const& bot)
{
    return bot.hasUnitMovementFlag(MOVEFLAG_SWIMMING);
}

bool BotSwim::isWayClear(Player& bot, LocationVector const& place)
{
    const LocationVector own = bot.GetPosition();
    LocationVector end;
    return freeWay(bot, own, place, end) > own.getExactDist(place) - SampleStep;
}

bool BotSwim::swimToward(Player& bot, LocationVector const& place, uint32_t moveId)
{
    const LocationVector own = bot.GetPosition();
    const WaterPlace here = look(bot, own);
    const WaterPlace there = look(bot, place);
    const float surface = (here.isWater ? here.level : own.z) - floatDepth(bot);
    const float flat = std::hypot(place.x - own.x, place.y - own.y);

    // At the water level until it is above the place, then down to it. Not without the breath
    // for the way there and back.
    LocationVector aim(place.x, place.y, surface, 0.0f);
    if (isDeep(bot, there) && !there.isDeadly && place.z < there.level - bot.getNoseLevel())
    {
        const float depth = there.level - place.z;
        if (flat <= depth * 2.0f + 5.0f || own.z < surface - 2.0f)
        {
            const bool hasBreath = bot.m_isWaterBreathingEnabled || !worldConfig.server.enableBreathing;
            if (!hasBreath && !canDive(bot.m_underwaterTime, own.getExactDist(place), depth, bot.getSpeedRate(TYPE_SWIM, true)))
                return false;

            aim.z = std::max(place.z, there.ground + 0.5f);
        }
    }

    const float length = own.getExactDist(aim);
    if (length < 0.5f)
        return true;

    // straight to it, and when something is in the way past it on one of its sides
    const float direction = std::atan2(aim.y - own.y, aim.x - own.x);
    const float reach = std::min(length, Stretch);
    for (const float turn : { 0.0f, 0.6f, -0.6f, 1.2f, -1.2f })
    {
        LocationVector to(own.x + (aim.x - own.x) * reach / length, own.y + (aim.y - own.y) * reach / length, own.z + (aim.z - own.z) * reach / length, 0.0f);
        if (turn != 0.0f)
        {
            const float side = std::min(reach, Stretch / 2.0f);
            to = LocationVector(own.x + std::cos(direction + turn) * side, own.y + std::sin(direction + turn) * side, to.z, 0.0f);
        }

        LocationVector end;
        if (freeWay(bot, own, to, end) < std::min(reach, SampleStep) * 0.9f)
            continue;

        bot.getMovementManager()->movePoint(moveId, end.x, end.y, end.z, false);
        return true;
    }

    return false;
}

bool BotSwim::step(Player& bot, BotState& state)
{
    SwimState& swim = state.swim;

    WaterPlace water;
    bool isInDeep = false;
    const LocationVector own = bot.GetPosition();
    if (!bot.isOnTaxi() && !bot.isOnVehicle() && bot.GetTransport() == nullptr && !bot.IsFlying() && worldConfig.terrainCollision.isCollisionEnabled)
    {
        // (on a pier or a bridge the ground is above the water)
        water = look(bot, own);
        isInDeep = isDeep(bot, water) && !water.isDeadly && own.z < water.level + 0.5f;
    }

    if (isInDeep != swim.isSwimming)
    {
        swim.isSwimming = isInDeep;
        if (isInDeep)
        {
            ++m_swims;
            bot.addUnitMovementFlag(MOVEFLAG_SWIMMING);

            // no mount swims, and the rest of the way is looked for anew: through the water
            sBotMgr.setMounted(bot, state, false);
            if (!bot.movespline->Finalized())
                bot.stopMoving();
        }
        else
        {
            bot.removeUnitMovementFlag(MOVEFLAG_SWIMMING);
            bot.propagateSpeedChange();
            swim.isSurfacing = false;
        }
    }

    // What the movement packets of a client do for a player. Its level of the water is only what
    // the player saw when it went in, the bot knows the real one.
    WorldSession* session = bot.getSession();
    const bool wasUnder = (bot.m_underwaterState & UNDERWATERSTATE_UNDERWATER) != 0;
    if (isInDeep || (bot.m_underwaterState & (UNDERWATERSTATE_SWIMMING | UNDERWATERSTATE_UNDERWATER)) != 0)
    {
        MovementInfo info = *bot.getMovementInfo();
        info.changePosition(own.x, own.y, own.z, own.o);
        info.addMovementFlag(MOVEFLAG_MOVE_FORWARD);

        // (out of the water its head is above it in any case)
        session->m_wLevel = isInDeep ? water.level : own.z;
        session->m_bIsWLevelSet = true;
        bot.handleBreathing(info, session);
    }

    const bool isUnder = (bot.m_underwaterState & UNDERWATERSTATE_UNDERWATER) != 0;
    if (isUnder && !wasUnder)
        ++m_dives;

    if (!isInDeep || !bot.isAlive())
    {
        swim.isSurfacing = false;
        swim.hasAir = false;
        return false;
    }

    if (!isUnder)
    {
        swim.hasAir = true;
        swim.air = own;
    }

    if (!swim.isSurfacing)
    {
        if (!isUnder || !mustSurface(bot.m_underwaterTime, water.level - own.z, bot.getSpeedRate(TYPE_SWIM, true)))
            return false;

        swim.isSurfacing = true;
        ++m_surfaced;
        if (bot.isCastingSpell())
            bot.interruptSpell();
    }

    if (!isUnder)
    {
        // gets its breath back, unless something hits it
        if (bot.m_underwaterTime < bot.m_underwaterMaxTime / 10 * 9 && !bot.isInCombat())
            return true;

        swim.isSurfacing = false;
        return false;
    }

    if (bot.movespline->Finalized() && !bot.hasUnitStateFlag(UNIT_STATE_ROOTED | UNIT_STATE_STUNNED))
    {
        // straight up, or back to where it came down
        const LocationVector above(own.x, own.y, water.level - floatDepth(bot), 0.0f);
        LocationVector end;
        if (freeWay(bot, own, above, end) > above.z - own.z - 1.0f || !swim.hasAir)
            bot.getMovementManager()->movePoint(MoveIdSurface, above.x, above.y, above.z, false);
        else if (!swimToward(bot, swim.air, MoveIdSurface))
            BotWalk::walkToward(bot, swim.air, MoveIdSurface);
    }
    return true;
}

SwimTotals BotSwim::getTotals() const
{
    SwimTotals totals;
    totals.swims = m_swims.load();
    totals.dives = m_dives.load();
    totals.surfaced = m_surfaced.load();
    return totals;
}
