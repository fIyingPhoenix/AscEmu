/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotDungeonEvent.hpp"
#include "BotMgr.hpp"
#include "BotWorld.hpp"

#include "Management/Gossip/GossipMenu.hpp"
#include "Management/Gossip/GossipScript.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/GameObject.h"
#include "Objects/GameObjectDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/GameObjectAIScript.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Bots;

namespace
{
    constexpr uint32_t MoveIdEvent = 0xB07B;

    constexpr float UseRange = 4.5f;            // yards at which it talks or presses
    constexpr float FindRange = 15.0f;          // ... around the place of the spawn in which the thing is looked for
    constexpr float EscortRange = 12.0f;        // ... it keeps to a creature that is on its way
    constexpr float EscortLost = 120.0f;

    constexpr uint32_t WalkTime = 90000;        // ms to get to one of them
    constexpr uint32_t WaitTime = 8000;         // ms for what it has set off
    constexpr uint32_t EscortStart = 20000;     // ms in which a creature sets out after a talk
    constexpr uint32_t EscortIdle = 60000;      // ms one on its way stands before it is left
    constexpr uint8_t MaxTalks = 4;             // menus one after the other

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    /// what had no way or no boss is looked at once more, a boss the group has killed is not
    void lookAgain(BotState& state, DungeonRoute const& route)
    {
        const size_t count = std::min(route.points.size(), DungeonRoute::Limit);
        for (size_t i = 0; i < count; ++i)
        {
            const uint64_t bit = uint64_t{ 1 } << (i % 64);
            if (!route.points[i].boss || (state.routeKilled[i / 64] & bit) != 0)
                continue;

            state.routeDone[i / 64] &= ~bit;
            state.routeSeen[i / 64] &= ~bit;
            state.routeMissing[i / 64] &= ~bit;
        }

        state.skipGuids.fill(0);
        state.aimBlocked = 0xFFFF;
        state.aimAskedAt = 0;
        state.progressTimer = 0;
    }
}

BotDungeonEvent& BotDungeonEvent::getInstance()
{
    static BotDungeonEvent instance;
    return instance;
}

DungeonEventTotals BotDungeonEvent::getTotals() const
{
    DungeonEventTotals totals;
    totals.pressed = m_pressed.load();
    totals.talked = m_talked.load();
    totals.escorts = m_escorts.load();
    return totals;
}

bool BotDungeonEvent::follow(Player& bot, BotState& state, DungeonRoute const* route)
{
    DungeonEventState& event = state.dungeonEvent;
    const uint32_t now = Util::getMSTime();

    if (event.escortGuid != 0)
    {
        Creature const* escort = bot.getWorldMapCreature(event.escortGuid);
        const bool hasSetOut = event.escortMovedAt != 0;
        if (escort == nullptr || !escort->IsInWorld() || !escort->isAlive() || bot.GetPosition().getExactDist(escort->GetPosition()) > EscortLost)
        {
            event.escortGuid = 0;
        }
        else
        {
            const LocationVector place = escort->GetPosition();
            if (place.getExactDist(event.escortPlace) > 2.0f)
            {
                if (!hasSetOut)
                    m_escorts.fetch_add(1, std::memory_order_relaxed);

                event.escortPlace = place;
                event.escortMovedAt = std::max<uint32_t>(now, 1);
                event.waitUntil = 0;
            }
            else if (hasSetOut ? isReached(now, event.escortMovedAt + EscortIdle) : event.waitUntil == 0 || isReached(now, event.waitUntil))
            {
                event.escortGuid = 0;
            }
        }

        if (event.escortGuid == 0)
        {
            event.escortMovedAt = 0;
            event.waitUntil = 0;

            // it has led the group somewhere, or opened something
            if (hasSetOut && route != nullptr)
                lookAgain(state, *route);
            return false;
        }

        const LocationVector place = escort->GetPosition();
        if (bot.GetPosition().getExactDist(place) > EscortRange)
        {
            if (bot.movespline->Finalized() && !bot.isCastingSpell())
                bot.getMovementManager()->movePoint(MoveIdEvent, place.x, place.y, place.z, true);
        }
        else if (!bot.movespline->Finalized())
        {
            bot.stopMoving();
        }
        return true;
    }

    if (event.waitUntil == 0)
        return false;

    if (!isReached(now, event.waitUntil))
        return true;

    event.waitUntil = 0;
    return false;
}

bool BotDungeonEvent::hasWork(BotState const& state, DungeonRoute const& route) const
{
    DungeonEventState const& event = state.dungeonEvent;
    if (event.uses >= worldConfig.bots.dungeonEvents)
        return false;

    bool isUnused = false;
    const size_t count = std::min(route.events.size(), DungeonRoute::EventLimit);
    for (size_t i = 0; i < count && !isUnused; ++i)
        isUnused = (event.used[i / 64] & (uint64_t{ 1 } << (i % 64))) == 0;

    if (!isUnused)
        return false;

    const size_t points = std::min(route.points.size(), DungeonRoute::Limit);
    for (size_t i = 0; i < points; ++i)
    {
        if (route.points[i].boss && (state.routeKilled[i / 64] & (uint64_t{ 1 } << (i % 64))) == 0)
            return true;
    }

    return false;
}

bool BotDungeonEvent::step(Player& bot, BotState& state, DungeonRoute const& route)
{
    if (!hasWork(state, route))
        return false;

    DungeonEventState& event = state.dungeonEvent;
    const uint32_t now = Util::getMSTime();
    const LocationVector own = bot.GetPosition();
    const size_t count = std::min(route.events.size(), DungeonRoute::EventLimit);

    if (event.target >= count)
    {
        float nearest = 0.0f;
        for (size_t i = 0; i < count; ++i)
        {
            if ((event.used[i / 64] & (uint64_t{ 1 } << (i % 64))) != 0)
                continue;

            // one on the own floor before one above or below
            LocationVector const& place = route.events[i].pos;
            const float measure = std::hypot(own.x - place.x, own.y - place.y) + 3.0f * std::fabs(own.z - place.z);
            if (event.target < count && measure >= nearest)
                continue;

            event.target = static_cast<uint16_t>(i);
            nearest = measure;
        }

        if (event.target >= count)
            return false;

        event.targetUntil = now + WalkTime;
    }

    EventPoint const& point = route.events[event.target];
    const auto finish = [&event]()
    {
        event.used[event.target / 64] |= uint64_t{ 1 } << (event.target % 64);
        event.target = 0xFFFF;
    };

    if (own.getExactDist(point.pos) > UseRange)
    {
        // (no way to it, or a long one: another one is tried at the next look)
        if (isReached(now, event.targetUntil))
            finish();
        else if (bot.movespline->Finalized() && !bot.isCastingSpell())
            bot.getMovementManager()->movePoint(MoveIdEvent, point.pos.x, point.pos.y, point.pos.z, true);
        return true;
    }

    if (!bot.movespline->Finalized())
        bot.stopMoving();

    bot.setFacing(bot.getAbsoluteAngle(point.pos));
    queueUse(bot, point.entry, point.pos, point.isObject);

    ++event.uses;
    event.waitUntil = std::max<uint32_t>(now + WaitTime, 1);
    finish();
    lookAgain(state, route);
    return true;
}

// As a task of the map, where the packets of a player are handled.
void BotDungeonEvent::queueUse(Player& bot, uint32_t entry, LocationVector const& place, bool isObject)
{
    WorldMap* map = bot.getWorldMap();
    map->queueMapTask([this, map, guidLow = bot.getGuidLow(), entry, place, isObject]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || !player->isAlive() || player->isInCombat())
            return;

        if (isObject)
        {
            std::vector<GameObject*> objects;
            map->getSpatialIndex().collectObjectsInRange<GameObject>(place, FindRange, objects);
            for (GameObject* object : objects)
            {
                if (object != nullptr && object->IsInWorld() && object->getEntry() == entry && object->getState() == GO_STATE_CLOSED
                    && (object->getFlags() & GO_FLAG_NONSELECTABLE) == 0)
                {
                    press(*player, *object);
                    return;
                }
            }
            return;
        }

        std::vector<Creature*> creatures;
        map->getSpatialIndex().collectObjectsInRange<Creature>(place, FindRange, creatures);
        for (Creature* creature : creatures)
        {
            if (creature == nullptr || !creature->IsInWorld() || creature->getEntry() != entry || !creature->isAlive() || creature->isInCombat()
                || player->isValidAttackableTarget(creature))
                continue;

            BotState* state = player->getSession() != nullptr ? player->getSession()->getBotState() : nullptr;
            if (!talk(*player, *creature) || state == nullptr)
                return;

            // the next looks see whether it sets out
            DungeonEventState& event = state->dungeonEvent;
            event.escortGuid = creature->getGuid();
            event.escortPlace = creature->GetPosition();
            event.escortMovedAt = 0;
            event.waitUntil = std::max<uint32_t>(Util::getMSTime() + EscortStart, 1);
            return;
        }
    });
}

// A click, as the server handles that of a player.
void BotDungeonEvent::press(Player& bot, GameObject& object)
{
    if (object.GetScript() != nullptr)
        object.GetScript()->OnActivate(&bot);

    if (bot.getWorldMap()->getScript() != nullptr)
        bot.getWorldMap()->getScript()->OnGameObjectActivate(&object, &bot);

    object.onUse(&bot);
    m_pressed.fetch_add(1, std::memory_order_relaxed);
}

// The first thing that can be said, until the creature has nothing more to hear. False: it had nothing to choose.
bool BotDungeonEvent::talk(Player& bot, Creature& creature)
{
    GossipScript* script = GossipScript::getInterface(&creature);
    if (script == nullptr)
        return false;

    GossipRecorder recorder;
    script->onHello(&creature, &bot);

    bool hasChosen = false;
    for (uint8_t i = 0; i < MaxTalks; ++i)
    {
        uint32_t option = 0;
        uint32_t menu = 0;
        if (!recorder.takeChoice(option, menu))
            break;

        script->onSelectOption(&creature, &bot, option, nullptr, menu);
        hasChosen = true;

        // (the talk may have begun a fight, or taken one of them away)
        if (!creature.IsInWorld() || !bot.IsInWorld() || !creature.isAlive() || creature.isInCombat())
            break;
    }

    if (hasChosen)
        m_talked.fetch_add(1, std::memory_order_relaxed);

    return hasChosen;
}
