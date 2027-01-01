/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Map/Maps/WorldMap.hpp"
#include "Objects/GameObject.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <set>
#include <vector>

// Runs out once after it was started
class EventTimer
{
public:
    void start(uint32_t delayMs) { m_endTime = std::max<uint32_t>(Util::getMSTime() + delayMs, 1); }
    void stop() { m_endTime = 0; }
    bool isRunning() const { return m_endTime != 0; }

    bool hasElapsed()
    {
        if (m_endTime == 0 || static_cast<int32_t>(Util::getMSTime() - m_endTime) < 0)
            return false;

        m_endTime = 0;
        return true;
    }

private:
    uint32_t m_endTime = 0;
};

// Base for the maps whose events open doors and bring up objects.
// What an event did to an object is kept by its entry, so it also counts for objects
// that come into the world later, after a respawn or when a part of the map is loaded.
class DungeonEventScript : public InstanceScript
{
public:
    // the objects of hiddenEntries are not there until an event shows them
    explicit DungeonEventScript(WorldMap* map, std::initializer_list<uint32_t> hiddenEntries = {})
        : InstanceScript(map), m_hiddenEntries(hiddenEntries) {}

    virtual void onUpdate() {}
    virtual void onGameObjectAdded(GameObject* /*gameObject*/) {}

    void OnGameObjectPushToWorld(GameObject* gameObject) override
    {
        if (gameObject == nullptr)
            return;

        if (const auto itr = m_objectStates.find(gameObject->getEntry()); itr != m_objectStates.end())
            gameObject->setState(itr->second);

        if (const auto itr = m_objectUsable.find(gameObject->getEntry()); itr != m_objectUsable.end())
            applyUsable(gameObject, itr->second);

        // hidden with the next update, the object is still on its way into the world
        if (m_hiddenEntries.contains(gameObject->getEntry()))
            m_objectsToHide.push_back(gameObject->getGuid());

        onGameObjectAdded(gameObject);
    }

    void UpdateEvent() override
    {
        for (const uint64_t guid : m_objectsToHide)
            if (GameObject* gameObject = getGameObjectByGuid(WoWGuid(guid)); gameObject != nullptr && m_hiddenEntries.contains(gameObject->getEntry()))
                setGameObjectHidden(gameObject, true);

        m_objectsToHide.clear();

        onUpdate();
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // objects

    void setObjectState(uint32_t entry, GameObjectState state)
    {
        m_objectStates[entry] = state;
        setGameObjectStateForEntry(entry, state);
    }

    void openDoor(uint32_t entry) { setObjectState(entry, GO_STATE_OPEN); }
    void closeDoor(uint32_t entry) { setObjectState(entry, GO_STATE_CLOSED); }

    void setObjectUsable(uint32_t entry, bool usable)
    {
        m_objectUsable[entry] = usable;
        for (GameObject* gameObject : getGameObjectsSetForEntry(entry))
            applyUsable(gameObject, usable);
    }

    void showObjects(uint32_t entry)
    {
        m_hiddenEntries.erase(entry);
        for (GameObject* gameObject : getGameObjectsSetForEntry(entry))
            setGameObjectHidden(gameObject, false);
    }

    void hideObjects(uint32_t entry)
    {
        m_hiddenEntries.insert(entry);
        for (GameObject* gameObject : getGameObjectsSetForEntry(entry))
            setGameObjectHidden(gameObject, true);
    }

    void showObjectNear(uint32_t entry, Object const* object)
    {
        setGameObjectHidden(getClosestGameObjectForPosition(entry, object->GetPositionX(), object->GetPositionY(), object->GetPositionZ()), false);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // creatures and players

    Creature* getLivingCreature(uint32_t entry)
    {
        for (Creature* creature : getCreatureSetForEntry(entry))
            if (creature->isAlive())
                return creature;

        return nullptr;
    }

    Creature* spawnCreatureAt(uint32_t entry, LocationVector const& position)
    {
        return spawnCreature(entry, position.x, position.y, position.z, position.o);
    }

    void despawnCreatures(std::initializer_list<uint32_t> entries)
    {
        for (const uint32_t entry : entries)
            for (Creature* creature : getCreatureSetForEntry(entry))
                creature->despawn(500, 0);
    }

    // the dead ones come back at their place
    void respawnCreatures(std::initializer_list<uint32_t> entries)
    {
        for (const uint32_t entry : entries)
            for (Creature* creature : getCreatureSetForEntry(entry))
                if (!creature->isAlive())
                    creature->despawn(0, 1000);
    }

    Player* findLivingPlayer(LocationVector const& position, float range)
    {
        Player* closestPlayer = nullptr;
        float closestDistance = range;

        for (const auto& [guid, player] : mInstance->getPlayers())
        {
            if (player == nullptr || !player->isAlive() || player->isGMFlagSet())
                continue;

            const float distance = player->getDistance(position);
            if (distance <= closestDistance)
            {
                closestDistance = distance;
                closestPlayer = player;
            }
        }

        return closestPlayer;
    }

    std::map<uint32_t, Player*> getPlayers() const { return mInstance->getPlayers(); }
    Player* getPlayer(uint64_t guid) const { return mInstance->getPlayer(WoWGuid(guid)); }

    // heard in the whole dungeon, no matter how far away the creature is
    void yellToAll(Creature* creature, uint32_t textId)
    {
        const auto* text = sMySQLStore.getNpcScriptText(textId);
        if (creature == nullptr || text == nullptr)
            return;

        for (const auto& [guid, player] : mInstance->getPlayers())
            if (player != nullptr)
                creature->sendChatMessageToPlayer(CHAT_MSG_MONSTER_YELL, LANG_UNIVERSAL, text->text, player);
    }

    bool isAnyAlive(std::initializer_list<uint32_t> entries)
    {
        return std::ranges::any_of(entries, [this](uint32_t entry) { return getLivingCreature(entry) != nullptr; });
    }

    void attackNearestPlayer(Creature* creature, float range)
    {
        if (Player* player = findLivingPlayer(creature->GetPosition(), range))
            creature->getAIInterface()->attackStartIfCan(player);
    }

    // a place on the same height, the movement corrects it to the ground
    static LocationVector getRandomPositionNear(LocationVector const& center, float radius)
    {
        const auto offset = [radius]() { return Util::getRandomFloat(radius * 2.0f) - radius; };
        return { center.x + offset(), center.y + offset(), center.z, center.o };
    }

private:
    static void applyUsable(GameObject* gameObject, bool usable)
    {
        constexpr uint32_t blockingFlags = GO_FLAG_NONSELECTABLE | GO_FLAG_LOCKED | GO_FLAG_UNTARGETABLE | GO_FLAG_NOT_SELECTABLE;

        if (usable)
            gameObject->removeFlags(blockingFlags);
        else
            gameObject->addFlags(GO_FLAG_NOT_SELECTABLE);
    }

    std::set<uint32_t> m_hiddenEntries;
    std::vector<uint64_t> m_objectsToHide;
    std::map<uint32_t, GameObjectState> m_objectStates;
    std::map<uint32_t, bool> m_objectUsable;
};
