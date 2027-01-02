/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

// The part of BotQuest in which a bot uses its hands: it opens the crate a quest item lies
// in, pulls a lever, and uses what the giver has handed out on the creature the quest names.

#include "BotQuest.hpp"
#include "BotMgr.hpp"
#include "BotWorld.hpp"

#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/ObjectMgr.hpp"
#include "Management/QuestMgr.h"
#include "Management/QuestProperties.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/GameObject.h"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/GameObjectDefines.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/CreatureAIScript.hpp"
#include "Server/Script/GameObjectAIScript.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/LockTypes.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellCastTargets.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>

using namespace Bots;

namespace
{
    constexpr uint32_t MoveIdHands = 0xB07A;

    constexpr float SearchRange = 80.0f;        // yards around the bot in which it sees what it can use
    constexpr float HandRange = 3.5f;           // ... at which it uses an object
    constexpr float LootRange = 10.0f;
    constexpr float EmoteRange = 5.0f;
    constexpr float CastRange = 20.0f;          // ... at most, for an item that reaches further
    constexpr float MaxClimb = 12.0f;           // on another floor

    constexpr uint32_t WalkTime = 25000;        // ms to get to it
    constexpr uint32_t CastTime = 15000;        // ms for the spell
    constexpr uint32_t LootTime = 3000;
    constexpr uint32_t LookPause = 1500;        // ms until the next look when there was nothing
    constexpr uint32_t Forget = 90000;          // ms an object is left alone after the bot has used it or did not get to it

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    /// in the backpack or in one of the bags
    Item* findItem(Player& bot, uint32_t entry)
    {
        ItemInterface* items = bot.getItemInterface();
        for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        {
            if (Item* item = items->GetInventoryItem(slot); item != nullptr && item->getEntry() == entry)
                return item;
        }

        for (int16_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
        {
            Item const* bag = items->GetInventoryItem(bagSlot);
            if (bag == nullptr || !bag->isContainer() || bag->getItemProperties() == nullptr)
                continue;

            for (uint32_t slot = 0; slot < bag->getItemProperties()->ContainerSlots; ++slot)
            {
                if (Item* item = items->GetInventoryItem(bagSlot, static_cast<int16_t>(slot)); item != nullptr && item->getEntry() == entry)
                    return item;
            }
        }

        return nullptr;
    }

    bool isLeftAlone(QuestHands const& hands, uint64_t guid, uint32_t now)
    {
        for (size_t i = 0; i < hands.doneGuids.size(); ++i)
        {
            if (hands.doneGuids[i] == guid && !isReached(now, hands.doneUntil[i]))
                return true;
        }

        return false;
    }

    /// it has used it or did not get to it: on to the next one
    void letGo(QuestHands& hands, uint32_t now)
    {
        hands.doneGuids[hands.doneCursor] = hands.guid;
        hands.doneUntil[hands.doneCursor] = now + Forget;
        hands.doneCursor = static_cast<uint8_t>((hands.doneCursor + 1) % hands.doneGuids.size());
        hands.stage = HandStage::None;
        hands.guid = 0;
        hands.openUntil = 0;
        hands.nextAt = now + 500;
    }
}

// The spell a client casts on an object with that lock, for each kind of lock.
void BotQuest::findOpenSpells()
{
    for (const auto& [id, spellInfo] : *sSpellMgr.getSpellInfoMap())
    {
        if (spellInfo->getReagent(0) > 0 || spellInfo->getTotem(0) != 0)
            continue;

        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            const auto lockType = static_cast<uint32_t>(spellInfo->getEffectMiscValue(i));
            if (spellInfo->getEffect(i) != SPELL_EFFECT_OPEN_LOCK || !isCommonLock(lockType))
                continue;

            // (the first one is the one the client has always used)
            uint32_t& known = m_openSpells[lockType];
            if (known == 0 || id < known)
                known = id;
        }
    }
}

// 0: nothing a bot can open. `isOpen`: a click is enough, without a spell.
uint32_t BotQuest::openSpellFor(GameObjectProperties const& properties, bool& isOpen) const
{
    isOpen = false;
    const auto* lock = properties.getLockId() != 0 ? sLockStore.lookupEntry(properties.getLockId()) : nullptr;
    if (lock == nullptr)
    {
        isOpen = true;
        return 0;
    }

    bool hasKey = false;
    for (uint8_t i = 0; i < LOCK_NUM_CASES; ++i)
    {
        hasKey |= lock->locktype[i] != 0;
        if (lock->locktype[i] != LOCK_KEY_SKILL)
            continue;

        if (const auto spell = m_openSpells.find(lock->lockmisc[i]); spell != m_openSpells.end() && spell->second != 0)
            return spell->second;
    }

    isOpen = !hasKey;
    return 0;
}

bool BotQuest::canUseObject(uint32_t entry) const
{
    GameObjectProperties const* properties = sMySQLStore.getGameObjectProperties(entry);
    if (properties == nullptr || (properties->type != GAMEOBJECT_TYPE_CHEST && properties->type != GAMEOBJECT_TYPE_GOOBER))
        return false;

    bool isOpen = false;
    return openSpellFor(*properties, isOpen) != 0 || isOpen;
}

// A friend of the side of the giver with something to say, and a script that hears the answer:
// without one the talk changes nothing and the quest would never be done.
bool BotQuest::isTalker(uint32_t entry, Giver const& giver, std::vector<SpawnRef> const& creatures)
{
    CreatureProperties const* properties = sMySQLStore.getCreatureProperties(entry);
    if (properties == nullptr || (properties->NPCFLags & UNIT_NPC_FLAG_GOSSIP) == 0 || sScriptMgr.get_creature_gossip(entry) == nullptr)
        return false;

    for (SpawnRef const& spawn : BotWorld::spawnsOf(creatures, entry))
    {
        if (spawn.mapId == giver.mapId && (spawn.friendly & giver.teams) == giver.teams)
            return true;
    }

    return false;
}

// The way leads past creatures that attack the bot and are much above its level. Looked at along
// a straight line: what the roads make of it is close enough. The first and the last yards do
// not count, the bot stands there or wants to be there.
bool BotQuest::isWayDangerous(Player const& bot, BotState const& state, LocationVector const& target) const
{
    if (m_world == nullptr || worldConfig.bots.questDangerLevels == 0)
        return false;

    return m_world->leadsThroughDanger(bot.GetMapId(), bot.GetPosition(), target, bot.getLevel() + worldConfig.bots.questDangerLevels, state.plan.teamBit);
}

// True: the bot is busy with its hands, nothing else is decided.
bool BotQuest::useHands(Player& bot, BotState& state, uint32_t now)
{
    QuestHands& hands = state.quest.hands;
    if (hands.stage == HandStage::None)
        return false;

    if (isReached(now, hands.until))
    {
        if (bot.getLootGuid() == hands.guid && hands.guid != 0)
            sBotMgr.releaseLoot(bot, hands.guid);

        letGo(hands, now);
        return false;
    }

    switch (hands.stage)
    {
        case HandStage::Walking:
        {
            Object* target = bot.getWorldMapObject(hands.guid);
            if (target == nullptr || !target->IsInWorld())
            {
                letGo(hands, now);
                return false;
            }

            const LocationVector own = bot.GetPosition();
            const LocationVector place = target->GetPosition();
            if (own.getExactDist(place) <= hands.range)
            {
                if (!bot.movespline->Finalized())
                    bot.stopMoving();

                sBotMgr.setMounted(bot, state, false);
                sBotMgr.setSitting(bot, state, false);
                bot.setFacing(bot.getAbsoluteAngle(place));

                hands.stage = HandStage::Using;
                hands.until = now + CastTime;
                queueTask(bot, state.quest, Task::Use, 0, now);
                return true;
            }

            if (sBotWalk.approach(bot, state.shortWalk, hands.guid, place, MoveIdHands, bot.movespline->Finalized()) != WalkStep::Blocked)
                return true;

            letGo(hands, now);
            return false;
        }
        case HandStage::Using:
        {
            if (bot.isCastingSpell())
                return true;

            // the spell has opened the loot
            if (bot.getLootGuid() == hands.guid)
            {
                // it kneels there for a moment, for everybody to see
                if (hands.openUntil == 0)
                    hands.openUntil = std::max<uint32_t>(now + BotMgr::getLootTime(), 1);

                if (!isReached(now, hands.openUntil))
                    return true;

                hands.openUntil = 0;
                hands.stage = HandStage::Looting;
                hands.until = now + LootTime;
                queueTask(bot, state.quest, Task::TakeLoot, 0, now);
                return true;
            }

            // (a moment for what a finished spell sets off)
            if (!isReached(now, hands.usedAt + 1000))
                return true;

            letGo(hands, now);
            return false;
        }
        default:
            // the task of the map has not run yet
            return true;
    }
}

// The bot is where a quest wants something used: it looks for the nearest one. True: it goes there.
bool BotQuest::reachFor(Player& bot, BotState& state, Goal const& goal, uint32_t now)
{
    QuestHands& hands = state.quest.hands;
    if (!isReached(now, hands.nextAt) && hands.nextAt != 0)
        return false;

    hands.nextAt = std::max<uint32_t>(now + LookPause, 1);

    const LocationVector own = bot.GetPosition();
    const auto isWanted = [this, &goal](uint32_t entry)
    {
        for (uint32_t i = 0; i < goal.targetCount; ++i)
        {
            if (m_targets[goal.firstTarget + i] == entry)
                return true;
        }

        return false;
    };

    Object* nearest = nullptr;
    float nearestDistance = SearchRange;
    const auto consider = [&](Object* object)
    {
        const LocationVector place = object->GetPosition();
        const float distance = own.getExactDist(place);
        if (distance >= nearestDistance || std::fabs(own.z - place.z) > std::max(MaxClimb, distance * 0.6f) || isLeftAlone(hands, object->getGuid(), now))
            return;

        nearest = object;
        nearestDistance = distance;
    };

    hands.range = HandRange;
    if (goal.kind == GoalKind::Cast)
    {
        SpellInfo const* spell = goal.spell != 0 ? sSpellMgr.getSpellInfo(goal.spell) : nullptr;
        if (spell == nullptr && goal.emote == 0 && !goal.isTalk)
            return false;

        // on nobody, or on the bot itself: where it stands
        if (goal.targetCount == 0)
        {
            nearest = &bot;
        }
        else
        {
            hands.range = spell != nullptr ? std::clamp(spell->getMaxRange(false, &bot) * 0.7f, HandRange, CastRange) : EmoteRange;

            thread_local std::vector<Creature*> s_creatures;
            s_creatures.clear();
            bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(own, SearchRange, s_creatures);
            for (Creature* creature : s_creatures)
            {
                if (creature != nullptr && creature->IsInWorld() && isWanted(creature->getEntry()) && creature->isAlive())
                    consider(creature);
            }
        }
    }
    else
    {
        thread_local std::vector<GameObject*> s_objects;
        s_objects.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<GameObject>(own, SearchRange, s_objects);
        for (GameObject* object : s_objects)
        {
            if (object != nullptr && object->IsInWorld() && isWanted(object->getEntry()) && (object->getFlags() & GO_FLAG_NONSELECTABLE) == 0)
                consider(object);
        }
    }

    if (nearest == nullptr)
        return false;

    hands.guid = nearest->getGuid();
    hands.spell = goal.spell;
    hands.item = goal.item;
    hands.emote = goal.emote;
    hands.isTalk = goal.isTalk;
    hands.stage = HandStage::Walking;
    hands.until = now + WalkTime;
    return true;
}

// As a task of the map, where the packets of a player are handled.
void BotQuest::useTarget(Player& bot, BotState& state)
{
    QuestHands& hands = state.quest.hands;
    if (hands.stage != HandStage::Using)
        return;

    hands.usedAt = Util::getMSTime();
    if (bot.isInCombat() || bot.isCastingSpell())
        return;

    if (hands.isTalk)
    {
        Creature* creature = bot.getWorldMapCreature(hands.guid);
        if (creature == nullptr || !creature->isAlive() || creature->isInCombat() || bot.CalcDistance(creature) > LootRange)
            return;

        // (a client tells the server that it has turned to somebody: the creature stops)
        creature->pauseMovement(30000);
        talkTo(bot, *creature);
        return;
    }

    // what the handler of the emote of a client does
    if (hands.emote != 0)
    {
        Unit* target = bot.getWorldMapUnit(hands.guid);
        const auto* entry = sEmotesTextStore.lookupEntry(hands.emote);
        if (target == nullptr || entry == nullptr)
            return;

        Creature* creature = target->isCreature() ? static_cast<Creature*>(target) : nullptr;
        bot.setTargetGuid(creature != nullptr ? hands.guid : 0);
        BotHuman::showEmote(bot, creature != nullptr && creature->GetCreatureProperties() != nullptr ? creature->GetCreatureProperties()->Name : std::string(), hands.guid, hands.emote);

        if (creature != nullptr && creature->GetScript() != nullptr)
            creature->GetScript()->OnEmote(&bot, static_cast<EmoteType>(entry->textId[0]));

        uint64_t guid = hands.guid;
        sQuestMgr.OnPlayerEmote(&bot, hands.emote, guid);
        return;
    }

    // what the giver handed out, or a spell the bot knows
    if (hands.spell != 0)
    {
        SpellInfo const* spellInfo = sSpellMgr.getSpellInfo(hands.spell);
        Item* item = hands.item != 0 ? findItem(bot, hands.item) : nullptr;
        if (spellInfo == nullptr || (hands.item != 0 && item == nullptr))
            return;

        Spell* spell = sSpellMgr.newSpell(&bot, spellInfo, false, nullptr);
        if (spell == nullptr)
            return;

        if (item != nullptr)
            spell->setItemCaster(item);

        bot.setTargetGuid(hands.guid != bot.getGuid() ? hands.guid : 0);
        SpellCastTargets targets(hands.guid);
        spell->prepare(&targets);
        return;
    }

    GameObject* object = bot.getWorldMapGameObject(hands.guid);
    if (object == nullptr || object->GetGameObjectProperties() == nullptr || bot.CalcDistance(object) > LootRange)
        return;

    bool isOpen = false;
    if (const uint32_t openSpell = openSpellFor(*object->GetGameObjectProperties(), isOpen); openSpell != 0)
    {
        Spell* spell = sSpellMgr.newSpell(&bot, sSpellMgr.getSpellInfo(openSpell), false, nullptr);
        if (spell == nullptr)
            return;

        SpellCastTargets targets;
        targets.setGameObjectTarget(hands.guid);
        spell->prepare(&targets);
        return;
    }

    // a click, as the server handles that of a player
    if (object->GetScript() != nullptr)
        object->GetScript()->OnActivate(&bot);

    if (bot.getWorldMap()->getScript() != nullptr)
        bot.getWorldMap()->getScript()->OnGameObjectActivate(object, &bot);

    const bool isGoober = object->getGoType() == GAMEOBJECT_TYPE_GOOBER;
    object->onUse(&bot);
    if (isGoober)
        sQuestMgr.OnGameObjectActivate(&bot, object);
}

void BotQuest::takeFromTarget(Player& bot, BotState& state)
{
    QuestHands& hands = state.quest.hands;
    if (hands.stage != HandStage::Looting)
        return;

    GameObject* object = bot.getWorldMapGameObject(hands.guid);
    if (object != nullptr && object->IsLootable() && bot.CalcDistance(object) <= LootRange)
        sBotProfession.takeItems(bot, state, static_cast<GameObject_Lootable*>(object)->loot);

    // what a client does when it closes the window: an empty crate goes away and comes back later
    sBotMgr.releaseLoot(bot, hands.guid);
    m_handsUsed.fetch_add(1, std::memory_order_relaxed);
    letGo(hands, Util::getMSTime());
}
