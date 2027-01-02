/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotQuest.hpp"
#include "BotGear.hpp"
#include "BotMemory.hpp"
#include "BotMgr.hpp"
#include "BotWorld.hpp"

#include "Logging/Logger.hpp"
#include "Management/AchievementMgr.h"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/Loot/LootMgr.hpp"
#include "Management/Loot/LootTemplate.hpp"
#include "Management/ObjectMgr.hpp"
#include "Management/QuestLogEntry.hpp"
#include "Management/QuestMgr.h"
#include "Management/QuestProperties.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Objects/GameObject.h"
#include "Objects/GameObjectDefines.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/HookInterface.hpp"
#include "Server/Script/QuestScript.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>
#include <utility>

using namespace Bots;

namespace
{
    // yards around a giver in which the creatures and the areas of its quests have to be
    constexpr float ObjectiveRange = 1500.0f;
    // yards a bot walks on its map; further away, and to another map, it makes a journey.
    // It is more than the distance at which a bot counts as arrived at the end of a journey.
    constexpr float WalkLimit = 1600.0f;
    // the bot stands this close before it talks to a giver
    constexpr float ArriveRange = 12.0f;
    // ... and the giver is looked for this far around the bot, when the task runs
    constexpr float UseRange = 25.0f;
    // yards around a place of a quest in which the bot hunts for it
    constexpr float SiteRange = 70.0f;
    // two places of one objective are at least this far apart
    constexpr float SiteSpacing = 50.0f;
    // an area counts as walked into this close to its middle
    constexpr float ExploreRange = 30.0f;
    // side of the squares the givers are sorted into
    constexpr float GiverCellSize = 250.0f;

    constexpr uint32_t MaxSitesPerGoal = 8;
    constexpr uint32_t MaxTargetsPerGoal = 6;
    constexpr uint8_t MaxLootDepth = 3;         // a loot group inside a loot group inside ...

    constexpr uint32_t LookInterval = 3000;     // ms between two decisions
    constexpr uint32_t TaskTime = 5000;         // ms the map has to run a task
    constexpr uint32_t SiteTime = 45000;        // ms without progress after which the bot tries the next place
    constexpr uint32_t SearchPause = 60000;     // ms until the next look for a giver when there was none
    constexpr uint32_t HoldTravel = 60000;      // ms a bot with quests is kept from moving on to another hunting ground
    constexpr uint8_t MaxHandInFailures = 3;

    // a quest this many levels below the bot is not taken, nor one this many above
    constexpr uint32_t LevelsBelow = 4;
    constexpr uint32_t LevelsAbove = 2;

    constexpr uint32_t GameObjectBit = 0x80000000;  // QuestMgr marks the game objects that take a quest with it

    // quest sorts (QuestSort.dbc) of the holidays and other events: who gives these quests is
    // only there for some weeks. Battlegrounds and the tournament are with them.
    constexpr uint32_t EventSorts[] = { 22, 25, 41, 241, 284, 364, 365, 366, 368, 369, 370, 374, 375, 376 };

    // the world database marks a quest that an event of a script completes with this special flag
    constexpr uint32_t SpecialFlagScriptEvent = 0x02;

    enum class Skip : uint8_t
    {
        None,
        Repeatable,     // repeatable, daily, weekly
        Timed,
        Group,          // group, elite, dungeon, raid, pvp, escort
        Event,          // holidays
        Scripted,       // a script or an event of the server completes it
        Objective,      // a spell, an emote, a game object, money
        Level,          // above the level of the bots
        Taker,          // who takes it does not stand on a continent
        Nothing,        // no objective and the giver takes it itself
        ItemSource,     // an item that no creature of the continents drops
        Prey,           // what is hunted does not live near the giver, or is elite or a friend
        Count
    };

    float distance2d(LocationVector const& left, LocationVector const& right)
    {
        const float dx = left.x - right.x;
        const float dy = left.y - right.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    /// a time of Util::getMSTime() is reached, also when the counter wrapped around
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    uint64_t cellKey(uint32_t mapId, int32_t x, int32_t y)
    {
        return (static_cast<uint64_t>(mapId) << 32) | (static_cast<uint64_t>(static_cast<uint16_t>(x)) << 16) | static_cast<uint64_t>(static_cast<uint16_t>(y));
    }

    int32_t cellOf(float coordinate)
    {
        return static_cast<int32_t>(std::floor(coordinate / GiverCellSize));
    }

    uint64_t giverKey(uint32_t entry, bool isObject)
    {
        return (isObject ? uint64_t(1) << 32 : 0) | entry;
    }

    /// the item is handed to the player with the quest
    bool isGivenItem(QuestProperties const& quest, uint32_t itemId)
    {
        if (quest.srcitem == itemId)
            return true;

        for (const uint32_t given : quest.receive_items)
        {
            if (given == itemId)
                return true;
        }

        return false;
    }

    /// the item of the giver whose use casts the spell, 0: none
    uint32_t itemWithSpell(QuestProperties const& quest, uint32_t spellId)
    {
        const auto casts = [spellId](uint32_t itemId)
        {
            ItemProperties const* properties = itemId != 0 ? sMySQLStore.getItemProperties(itemId) : nullptr;
            if (properties == nullptr)
                return false;

            return std::any_of(std::begin(properties->Spells), std::end(properties->Spells), [spellId](auto const& itemSpell)
            {
                return itemSpell.Trigger == USE && itemSpell.Id > 0 && static_cast<uint32_t>(itemSpell.Id) == spellId;
            });
        };

        if (casts(quest.srcitem))
            return quest.srcitem;

        for (const uint32_t given : quest.receive_items)
        {
            if (casts(given))
                return given;
        }

        return 0;
    }

    /// what the quest itself says about whether a bot can do it
    Skip checkQuest(QuestProperties const& quest, uint32_t levelCap)
    {
        if (quest.is_repeatable != 0 || (quest.quest_flags & (QUEST_FLAGS_DAILY | QUEST_FLAGS_WEEKLY)) != 0)
            return Skip::Repeatable;

        if (quest.time != 0)
            return Skip::Timed;

        if (quest.type != 0 || quest.suggestedplayers > 1 || (quest.quest_flags & QUEST_FLAGS_FLAGS_PVP) != 0)
            return Skip::Group;

        if (std::find(std::begin(EventSorts), std::end(EventSorts), quest.quest_sort) != std::end(EventSorts))
            return Skip::Event;

        if (quest.pQuestScript != nullptr || quest.iscompletedbyspelleffect != 0 || (quest.special_flags & SpecialFlagScriptEvent) != 0)
            return Skip::Scripted;

        if ((quest.quest_flags & (QUEST_FLAGS_AUTO_REWARDED | QUEST_FLAGS_AUTOCOMPLETE)) != 0 || quest.reward_money < 0)
            return Skip::Objective;

        for (uint8_t i = 0; i < 4; ++i)
        {
            // a spell or an emote on a game object
            const bool isAct = quest.required_spell[i] != 0 || quest.required_emote[i] != 0;
            if (isAct && quest.required_mob_or_go[i] != 0 && quest.required_mobtype[i] != QUEST_MOB_TYPE_CREATURE)
                return Skip::Objective;

            // a text without a creature to count: a script counts it
            if (quest.required_mob_or_go[i] == 0 && !isAct && !quest.objectivetexts[i].empty())
                return Skip::Scripted;
        }

        // "escort him", "find out what happened": without an area to walk into a script decides
        if (!quest.endtext.empty() && quest.count_requiredtriggers == 0)
            return Skip::Scripted;

        if (quest.min_level > levelCap || quest.questlevel > static_cast<int32_t>(levelCap))
            return Skip::Level;

        return Skip::None;
    }

    /// finds the wanted items in the rows of a loot table, the loot groups it refers to included
    class DropFinder
    {
    public:
        explicit DropFinder(std::unordered_set<uint32_t> const& wanted) : m_wanted(wanted) {}

        void collect(LootRowSet const& rows, std::vector<uint32_t>& found, uint8_t depth)
        {
            for (LootEntry const& entry : rows.getIndependent())
                add(entry, found, depth);

            for (const auto& group : rows.getExclusive())
            {
                for (LootEntry const& entry : group.second)
                    add(entry, found, depth);
            }
        }

    private:
        void add(LootEntry const& entry, std::vector<uint32_t>& found, uint8_t depth)
        {
            if (entry.groupId != 0)
            {
                if (depth >= MaxLootDepth)
                    return;

                std::vector<uint32_t> const& items = ofGroup(entry.groupId, depth);
                found.insert(found.end(), items.begin(), items.end());
                return;
            }

            if (!entry.item.isCurrency && m_wanted.contains(entry.item.itemId))
                found.push_back(entry.item.itemId);
        }

        /// a group is shared by many creatures: it is read once
        std::vector<uint32_t> const& ofGroup(uint32_t groupId, uint8_t depth)
        {
            if (const auto itr = m_groups.find(groupId); itr != m_groups.end())
                return itr->second;

            std::vector<uint32_t> items;
            if (LootRowSet const* rows = sLootMgr.getLootGroup(groupId))
                collect(*rows, items, static_cast<uint8_t>(depth + 1));

            std::sort(items.begin(), items.end());
            items.erase(std::unique(items.begin(), items.end()), items.end());
            return m_groups.emplace(groupId, std::move(items)).first->second;
        }

        std::unordered_set<uint32_t> const& m_wanted;
        std::unordered_map<uint32_t, std::vector<uint32_t>> m_groups;
    };
}

QuestState const* Bots::questTargetsOf(Player const& bot)
{
    WorldSession const* session = bot.getSession();
    if (session == nullptr)
        return nullptr;

    BotState const* state = session->getBotState();
    return state != nullptr && state->quest.wantedCount != 0 ? &state->quest : nullptr;
}

BotQuest& BotQuest::getInstance()
{
    static BotQuest mInstance;
    return mInstance;
}

void BotQuest::build(BotWorld const& world, uint32_t levelCap)
{
    if (m_built || !worldConfig.bots.questsEnabled)
        return;

    m_built = true;

    const uint32_t startedAt = Util::getMSTime();
    std::vector<SpawnRef> const& creatures = world.creatureSpawns();
    std::vector<SpawnRef> const& objects = world.questObjectSpawns();

    const auto& onlyMaps = worldConfig.bots.onlyMaps;
    const auto isAllowedMap = [&onlyMaps](uint32_t mapId) { return onlyMaps.empty() || std::find(onlyMaps.begin(), onlyMaps.end(), mapId) != onlyMaps.end(); };

    // a kill of these creatures counts as a kill of the creature a quest names
    m_world = &world;
    Sources sources{ creatures, objects, {}, {}, {} };
    findOpenSpells();
    for (const auto& [entry, properties] : *sMySQLStore.getCreaturePropertiesStore())
    {
        for (const uint32_t credit : properties.killcredit)
        {
            if (credit != 0)
                sources.credits[credit].push_back(entry);
        }
    }

    struct Candidate
    {
        QuestProperties const* quest;
        uint32_t giverIndex;
    };

    std::vector<Candidate> candidates;
    std::unordered_set<uint32_t> seenQuests;
    std::unordered_set<uint32_t> wantedItems;
    uint32_t skipped[static_cast<size_t>(Skip::Count)] = {};

    // the quests of who gives some, each quest with the first giver that is found for it
    const auto addGiver = [&](SpawnRef const& spawn, bool isObject, QuestRelationList const* relations)
    {
        if (relations == nullptr)
            return;

        bool hasGiver = false;
        for (const auto& relation : *relations)
        {
            if (relation == nullptr || relation->qst == nullptr || (relation->type & QUESTGIVER_QUEST_START) == 0)
                continue;

            QuestProperties const* quest = relation->qst;
            if (!seenQuests.insert(quest->id).second)
                continue;

            if (const Skip reason = checkQuest(*quest, levelCap); reason != Skip::None)
            {
                ++skipped[static_cast<size_t>(reason)];
                continue;
            }

            if (!hasGiver)
            {
                hasGiver = true;

                Giver giver;
                giver.entry = spawn.entry;
                giver.isObject = isObject;
                giver.mapId = spawn.mapId;
                giver.pos = spawn.pos;
                // who is nobody's friend (a goblin, a board) talks to both sides
                giver.teams = spawn.friendly != 0 ? spawn.friendly : (TeamBitAlliance | TeamBitHorde);
                m_givers.push_back(std::move(giver));
            }

            candidates.push_back({ quest, static_cast<uint32_t>(m_givers.size() - 1) });

            for (const uint32_t itemId : quest->required_item)
            {
                if (itemId != 0 && !isGivenItem(*quest, itemId))
                    wantedItems.insert(itemId);
            }
        }
    };

    uint32_t lastEntry = 0;
    for (SpawnRef const& spawn : creatures)
    {
        if (spawn.entry == lastEntry || !isAllowedMap(spawn.mapId))
            continue;

        lastEntry = spawn.entry;

        CreatureProperties const* properties = sMySQLStore.getCreatureProperties(spawn.entry);
        if (properties != nullptr && (properties->NPCFLags & UNIT_NPC_FLAG_QUESTGIVER) != 0)
            addGiver(spawn, false, sQuestMgr.GetCreatureQuestList(spawn.entry));
    }

    lastEntry = 0;
    for (SpawnRef const& spawn : objects)
    {
        if (spawn.entry == lastEntry || !isAllowedMap(spawn.mapId))
            continue;

        lastEntry = spawn.entry;
        addGiver(spawn, true, sQuestMgr.GetGOQuestList(spawn.entry));
    }

    // which creatures of the continents drop the items the quests ask for: one pass over the loot of the creatures
    if (!wantedItems.empty())
    {
        DropFinder finder(wantedItems);
        std::vector<uint32_t> found;

        for (const auto& [creatureEntry, lootTemplate] : sLootMgr.getCreatureLoot())
        {
            if (lootTemplate == nullptr || BotWorld::spawnsOf(creatures, creatureEntry).empty())
                continue;

            LootRowSet const* rows = lootTemplate->getRowSet(0);
            if (rows == nullptr)
                continue;

            found.clear();
            finder.collect(*rows, found, 0);
            if (found.empty())
                continue;

            std::sort(found.begin(), found.end());
            found.erase(std::unique(found.begin(), found.end()), found.end());
            for (const uint32_t itemId : found)
                sources.droppers[itemId].push_back(creatureEntry);
        }

        // ... and in which crates and plants they lie
        lastEntry = 0;
        for (SpawnRef const& spawn : objects)
        {
            if (spawn.entry == lastEntry)
                continue;

            lastEntry = spawn.entry;

            GameObjectProperties const* properties = sMySQLStore.getGameObjectProperties(spawn.entry);
            if (properties == nullptr || properties->type != GAMEOBJECT_TYPE_CHEST || properties->chest.loot_id == 0 || !canUseObject(spawn.entry))
                continue;

            const auto loot = sLootMgr.getGameobjectLoot().find(properties->chest.loot_id);
            LootRowSet const* rows = loot != sLootMgr.getGameobjectLoot().end() && loot->second != nullptr ? loot->second->getRowSet(0) : nullptr;
            if (rows == nullptr)
                continue;

            found.clear();
            finder.collect(*rows, found, 0);
            std::sort(found.begin(), found.end());
            found.erase(std::unique(found.begin(), found.end()), found.end());
            for (const uint32_t itemId : found)
                sources.holders[itemId].push_back(spawn.entry);
        }
    }

    for (const Candidate& candidate : candidates)
    {
        QuestProperties const& quest = *candidate.quest;
        Giver& giver = m_givers[candidate.giverIndex];

        QuestPlan plan;
        plan.quest = candidate.quest;
        plan.level = quest.questlevel > 0 ? static_cast<uint32_t>(quest.questlevel) : 0;
        plan.teams = giver.teams;
        plan.giverIndex = candidate.giverIndex;

        // who takes it: the one on the map of the giver that stands nearest to it, else any
        bool hasFinisher = false;
        float finisherDistance = 0.0f;
        if (const auto* finishers = sQuestMgr.getQuestFinisherEntries(quest.id))
        {
            for (const uint32_t finisher : *finishers)
            {
                const bool isObject = (finisher & GameObjectBit) != 0;
                for (SpawnRef const& spawn : BotWorld::spawnsOf(isObject ? objects : creatures, finisher & ~GameObjectBit))
                {
                    if (!isAllowedMap(spawn.mapId))
                        continue;

                    const bool sameMap = spawn.mapId == giver.mapId;
                    const float distance = sameMap ? distance2d(spawn.pos, giver.pos) : 1000000.0f;
                    if (hasFinisher && distance >= finisherDistance)
                        continue;

                    hasFinisher = true;
                    finisherDistance = distance;
                    plan.finisherEntry = spawn.entry;
                    plan.finisherIsObject = isObject;
                    plan.finisherMap = spawn.mapId;
                    plan.finisherPos = spawn.pos;
                    plan.teams = giver.teams & (spawn.friendly != 0 ? spawn.friendly : (TeamBitAlliance | TeamBitHorde));
                }
            }
        }

        if (!hasFinisher || plan.teams == 0)
        {
            ++skipped[static_cast<size_t>(Skip::Taker)];
            continue;
        }

        const size_t goalsBefore = m_goals.size();
        const size_t targetsBefore = m_targets.size();
        const size_t sitesBefore = m_sites.size();
        plan.firstGoal = static_cast<uint32_t>(goalsBefore);

        Skip reason = Skip::None;
        if (!resolveGoals(plan, giver, sources, levelCap))
        {
            // resolveGoals leaves the kind of what was missing in the last goal it tried
            reason = !m_goals.empty() && m_goals.size() > goalsBefore && m_goals.back().kind == GoalKind::Item ? Skip::ItemSource : Skip::Prey;
        }
        else if (plan.goalCount == 0 && plan.finisherEntry == giver.entry && plan.finisherIsObject == giver.isObject)
        {
            reason = Skip::Nothing;
        }

        if (reason != Skip::None)
        {
            m_goals.resize(goalsBefore);
            m_targets.resize(targetsBefore);
            m_sites.resize(sitesBefore);
            ++skipped[static_cast<size_t>(reason)];
            continue;
        }

        giver.plans.push_back(static_cast<uint32_t>(m_plans.size()));
        m_planByQuest[quest.id] = static_cast<uint32_t>(m_plans.size());
        m_plans.push_back(plan);
    }

    uint32_t giverCount = 0;
    for (uint32_t i = 0; i < m_givers.size(); ++i)
    {
        Giver const& giver = m_givers[i];
        if (giver.plans.empty())
            continue;

        ++giverCount;
        m_giverByEntry[giverKey(giver.entry, giver.isObject)] = i;
        m_giverCells[cellKey(giver.mapId, cellOf(giver.pos.x), cellOf(giver.pos.y))].push_back(i);
    }

    m_goals.shrink_to_fit();
    m_targets.shrink_to_fit();
    m_sites.shrink_to_fit();

    const auto count = [&skipped](Skip reason) { return skipped[static_cast<size_t>(reason)]; };
    sLogger.info("TestBots : quests: {} of {} quests with a giver on a continent can be done by bots, at {} givers ({} ms)",
        m_plans.size(), seenQuests.size(), giverCount, Util::getMSTime() - startedAt);
    sLogger.info("TestBots : quests left out: repeatable {}, timed {}, group/dungeon/raid/pvp {}, events {}, scripted {}, other objectives {}, level {}, nobody takes it {}, nothing to do {}, item source {}, nothing to hunt nearby {}",
        count(Skip::Repeatable), count(Skip::Timed), count(Skip::Group), count(Skip::Event), count(Skip::Scripted), count(Skip::Objective), count(Skip::Level),
        count(Skip::Taker), count(Skip::Nothing), count(Skip::ItemSource), count(Skip::Prey));

    m_ready.store(!m_plans.empty());
}

bool BotQuest::resolveGoals(QuestPlan& plan, Giver const& giver, Sources const& sources, uint32_t levelCap)
{
    std::vector<SpawnRef> const& creatures = sources.creatures;
    QuestProperties const& quest = *plan.quest;
    std::vector<uint32_t> entries;

    for (uint8_t i = 0; i < 4; ++i)
    {
        // a spell or an emote on a creature, or just for itself
        if (quest.required_spell[i] != 0 || quest.required_emote[i] != 0)
        {
            Goal goal;
            goal.kind = GoalKind::Cast;
            goal.index = i;
            goal.id = quest.required_mob_or_go[i] > 0 ? static_cast<uint32_t>(quest.required_mob_or_go[i]) : 0;
            goal.count = std::max<uint32_t>(1, quest.required_mob_or_go_count[i]);
            goal.spell = quest.required_spell[i];
            goal.item = goal.spell != 0 ? itemWithSpell(quest, goal.spell) : 0;
            goal.emote = goal.spell == 0 ? quest.required_emote[i] : 0;

            entries.clear();
            if (goal.id != 0)
                entries.push_back(goal.id);

            if ((goal.spell != 0 && sSpellMgr.getSpellInfo(goal.spell) == nullptr) || !addPlaceGoal(plan, goal, giver, creatures, entries))
                return false;
            continue;
        }

        if (quest.required_mob_or_go[i] <= 0 || quest.required_mob_or_go_count[i] == 0)
            continue;

        const uint32_t entry = static_cast<uint32_t>(quest.required_mob_or_go[i]);
        entries.assign(1, entry);

        // (loading turns the negative id of a game object around)
        if (quest.required_mobtype[i] == QUEST_MOB_TYPE_GAMEOBJECT)
        {
            Goal goal;
            goal.kind = GoalKind::Activate;
            goal.index = i;
            goal.id = entry;
            goal.count = quest.required_mob_or_go_count[i];
            if (!canUseObject(entry) || !addPlaceGoal(plan, goal, giver, sources.objects, entries))
                return false;
            continue;
        }

        // nobody to kill: somebody to talk to
        if (isTalker(entry, giver, creatures))
        {
            Goal goal;
            goal.kind = GoalKind::Cast;
            goal.index = i;
            goal.id = entry;
            goal.count = quest.required_mob_or_go_count[i];
            goal.isTalk = true;
            if (!addPlaceGoal(plan, goal, giver, creatures, entries))
                return false;
            continue;
        }

        if (const auto itr = sources.credits.find(entry); itr != sources.credits.end())
            entries.insert(entries.end(), itr->second.begin(), itr->second.end());

        Goal goal;
        goal.kind = GoalKind::Kill;
        goal.index = i;
        goal.id = entry;
        goal.count = quest.required_mob_or_go_count[i];
        if (!addHuntGoal(plan, goal, giver, creatures, entries, levelCap))
            return false;
    }

    for (uint8_t i = 0; i < MAX_REQUIRED_QUEST_ITEM; ++i)
    {
        const uint32_t itemId = quest.required_item[i];
        if (itemId == 0 || quest.required_itemcount[i] == 0 || isGivenItem(quest, itemId))
            continue;

        Goal goal;
        goal.kind = GoalKind::Item;
        goal.index = i;
        goal.id = itemId;
        goal.count = quest.required_itemcount[i];

        // what lies around is picked up, what does not is hunted for
        if (const auto itr = sources.holders.find(itemId); itr != sources.holders.end())
        {
            const size_t goalsBefore = m_goals.size();
            const size_t targetsBefore = m_targets.size();
            const size_t sitesBefore = m_sites.size();

            goal.kind = GoalKind::Gather;
            if (addPlaceGoal(plan, goal, giver, sources.objects, itr->second))
                continue;

            m_goals.resize(goalsBefore);
            m_targets.resize(targetsBefore);
            m_sites.resize(sitesBefore);
            goal.kind = GoalKind::Item;
        }

        const auto itr = sources.droppers.find(itemId);
        entries.clear();
        if (itr != sources.droppers.end())
            entries = itr->second;

        if (!addHuntGoal(plan, goal, giver, creatures, entries, levelCap))
            return false;
    }

    for (uint8_t i = 0; i < 4; ++i)
    {
        const uint32_t triggerId = quest.required_triggers[i];
        if (triggerId == 0)
            continue;

        Goal goal;
        goal.kind = GoalKind::Explore;
        goal.index = i;
        goal.id = triggerId;
        goal.count = 1;
        goal.firstSite = static_cast<uint32_t>(m_sites.size());
        goal.siteCount = 1;

        const auto* trigger = sAreaTriggerStore.lookupEntry(triggerId);
        const LocationVector place = trigger != nullptr ? LocationVector(trigger->x, trigger->y, trigger->z, 0.0f) : LocationVector();

        m_goals.push_back(goal);
        if (trigger == nullptr || trigger->mapId != giver.mapId || distance2d(place, giver.pos) > ObjectiveRange)
            return false;

        m_sites.push_back(place);
        ++plan.goalCount;
    }

    return true;
}

bool BotQuest::addHuntGoal(QuestPlan& plan, Goal goal, Giver const& giver, std::vector<SpawnRef> const& creatures, std::vector<uint32_t> const& entries, uint32_t levelCap)
{
    struct Place
    {
        float distance;
        LocationVector pos;
    };

    std::vector<Place> places;
    uint32_t teams = TeamBitAlliance | TeamBitHorde;
    uint32_t lowestLevel = 0;

    goal.firstTarget = static_cast<uint32_t>(m_targets.size());
    goal.firstSite = static_cast<uint32_t>(m_sites.size());

    // the goal is in the list from here on: when it cannot be done, the caller sees what kind it was
    m_goals.push_back(goal);
    Goal& added = m_goals.back();

    for (const uint32_t entry : entries)
    {
        if (added.targetCount >= MaxTargetsPerGoal)
            break;

        // what a bot that hunts alone attacks: no elite, no npc, no critter
        CreatureProperties const* properties = sMySQLStore.getCreatureProperties(entry);
        if (properties == nullptr || properties->Rank != 0 || properties->isBoss || properties->NPCFLags != 0)
            continue;

        if (properties->Type == 0 || properties->Type == UNIT_TYPE_CRITTER || properties->MinLevel == 0 || properties->MinLevel > levelCap)
            continue;

        uint32_t friendly = 0;
        bool livesHere = false;
        for (SpawnRef const& spawn : BotWorld::spawnsOf(creatures, entry))
        {
            if (spawn.mapId != giver.mapId)
                continue;

            const float distance = distance2d(spawn.pos, giver.pos);
            if (distance > ObjectiveRange)
                continue;

            livesHere = true;
            friendly |= spawn.friendly;
            places.push_back({ distance, spawn.pos });
        }

        if (!livesHere)
            continue;

        teams &= ~friendly;
        lowestLevel = lowestLevel == 0 ? properties->MinLevel : std::min(lowestLevel, properties->MinLevel);
        m_targets.push_back(entry);
        ++added.targetCount;
    }

    if (added.targetCount == 0 || (plan.teams & teams) == 0)
        return false;

    plan.teams &= teams;
    plan.targetLevel = std::max(plan.targetLevel, lowestLevel);

    // some places where they live, the nearest to the giver first and not two next to each other
    std::sort(places.begin(), places.end(), [](Place const& left, Place const& right) { return left.distance < right.distance; });
    for (Place const& place : places)
    {
        if (added.siteCount >= MaxSitesPerGoal)
            break;

        bool isNearOther = false;
        for (uint32_t i = 0; i < added.siteCount; ++i)
        {
            if (distance2d(m_sites[added.firstSite + i], place.pos) < SiteSpacing)
            {
                isNearOther = true;
                break;
            }
        }

        if (isNearOther)
            continue;

        m_sites.push_back(place.pos);
        ++added.siteCount;
    }

    ++plan.goalCount;
    return true;
}

// Something to use: where it stands. A spell on nobody is cast where the giver stands.
bool BotQuest::addPlaceGoal(QuestPlan& plan, Goal goal, Giver const& giver, std::vector<SpawnRef> const& spawns, std::vector<uint32_t> const& entries)
{
    std::vector<std::pair<float, LocationVector>> places;

    goal.firstTarget = static_cast<uint32_t>(m_targets.size());
    goal.firstSite = static_cast<uint32_t>(m_sites.size());
    m_goals.push_back(goal);
    Goal& added = m_goals.back();

    for (const uint32_t entry : entries)
    {
        if (added.targetCount >= MaxTargetsPerGoal)
            break;

        bool isHere = false;
        for (SpawnRef const& spawn : BotWorld::spawnsOf(spawns, entry))
        {
            const float distance = spawn.mapId == giver.mapId ? distance2d(spawn.pos, giver.pos) : ObjectiveRange + 1.0f;
            if (distance > ObjectiveRange)
                continue;

            isHere = true;
            places.emplace_back(distance, spawn.pos);
        }

        if (isHere)
        {
            m_targets.push_back(entry);
            ++added.targetCount;
        }
    }

    if (entries.empty())
        places.emplace_back(0.0f, giver.pos);

    std::sort(places.begin(), places.end(), [](auto const& left, auto const& right) { return left.first < right.first; });
    for (auto const& [distance, place] : places)
    {
        if (added.siteCount >= MaxSitesPerGoal)
            break;

        const auto first = m_sites.begin() + added.firstSite;
        if (std::any_of(first, m_sites.end(), [&place](LocationVector const& other) { return distance2d(other, place) < SiteSpacing; }))
            continue;

        m_sites.push_back(place);
        ++added.siteCount;
    }

    if (added.siteCount == 0)
        return false;

    ++plan.goalCount;
    return true;
}

QuestTotals BotQuest::getTotals() const
{
    QuestTotals totals;
    totals.accepted = m_accepted.load();
    totals.completed = m_completed.load();
    totals.abandoned = m_abandoned.load();
    totals.handsUsed = m_handsUsed.load();
    return totals;
}

bool BotQuest::keepsItem(Player const& bot, uint32_t itemEntry) const
{
    for (uint32_t slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        QuestLogEntry const* entry = bot.getQuestLogBySlotId(slot);
        if (entry == nullptr)
            continue;

        QuestProperties const* quest = entry->getQuestProperties();
        if (isGivenItem(*quest, itemEntry))
            return true;

        for (const uint32_t required : quest->required_item)
        {
            if (required == itemEntry)
                return true;
        }
    }

    return false;
}

void BotQuest::hold(QuestState& quest, uint32_t questId, uint32_t planIndex, uint32_t now) const
{
    if (quest.heldCount >= MaxHeldQuests)
        return;

    HeldQuest& held = quest.held[quest.heldCount++];
    held = HeldQuest{};
    held.questId = questId;
    held.planIndex = planIndex;
    held.progressAt = now;
}

void BotQuest::drop(QuestState& quest, uint32_t heldIndex) const
{
    if (heldIndex >= quest.heldCount)
        return;

    for (uint32_t i = heldIndex; i + 1 < quest.heldCount; ++i)
        quest.held[i] = quest.held[i + 1];

    --quest.heldCount;
}

bool BotQuest::isGoalDone(Player& bot, QuestPlan const& plan, Goal const& goal) const
{
    switch (goal.kind)
    {
        case GoalKind::Kill:
        case GoalKind::Activate:
        case GoalKind::Cast:
        {
            QuestLogEntry const* entry = bot.getQuestLogByQuestId(plan.quest->id);
            return entry == nullptr || entry->getMobCountByIndex(goal.index) >= goal.count;
        }
        case GoalKind::Item:
        case GoalKind::Gather:
        {
            return bot.getItemInterface()->GetItemCount(goal.id) >= goal.count;
        }
        case GoalKind::Explore:
        {
            QuestLogEntry const* entry = bot.getQuestLogByQuestId(plan.quest->id);
            return entry == nullptr || entry->getExploredAreaByIndex(goal.index) != 0;
        }
        default:
            return true;
    }
}

uint32_t BotQuest::progressOf(Player& bot, QuestPlan const& plan) const
{
    QuestLogEntry const* entry = bot.getQuestLogByQuestId(plan.quest->id);
    if (entry == nullptr)
        return 0;

    uint32_t progress = entry->canBeFinished() ? 100000 : 0;
    for (uint32_t i = 0; i < plan.goalCount; ++i)
    {
        Goal const& goal = m_goals[plan.firstGoal + i];
        switch (goal.kind)
        {
            case GoalKind::Kill:
            case GoalKind::Activate:
            case GoalKind::Cast:
                progress += entry->getMobCountByIndex(goal.index);
                break;
            case GoalKind::Item:
            case GoalKind::Gather:
                progress += std::min(bot.getItemInterface()->GetItemCount(goal.id), goal.count);
                break;
            case GoalKind::Explore:
                progress += entry->getExploredAreaByIndex(goal.index) != 0 ? 1 : 0;
                break;
            default:
                break;
        }
    }

    return progress;
}

void BotQuest::sync(Player& bot, QuestState& quest, uint32_t now)
{
    quest.synced = true;

    const uint32_t guidLow = bot.getGuidLow();
    const uint32_t unixNow = static_cast<uint32_t>(UNIXTIME);

    std::vector<Stall> stalls;
    {
        std::lock_guard<std::mutex> guard(m_memoryMutex);
        if (const auto itr = m_memory.find(guidLow); itr != m_memory.end())
        {
            quest.blacklist = itr->second.blacklist;
            stalls = itr->second.stalls;
        }
    }

    // the quests the character has from its last login
    std::vector<Stall> seen;
    for (uint32_t slot = 0; slot < MAX_QUEST_LOG_SIZE && quest.heldCount < MaxHeldQuests; ++slot)
    {
        QuestLogEntry const* entry = bot.getQuestLogBySlotId(slot);
        if (entry == nullptr)
            continue;

        const uint32_t questId = entry->getQuestProperties()->id;
        const auto planItr = m_planByQuest.find(questId);
        if (planItr == m_planByQuest.end())
            continue;

        hold(quest, questId, planItr->second, now);
        HeldQuest& held = quest.held[quest.heldCount - 1];
        held.progress = progressOf(bot, m_plans[planItr->second]);

        // nothing moved since a login before this one: the time of it counts on
        Stall stall{ questId, held.progress, unixNow };
        for (Stall const& known : stalls)
        {
            if (known.questId == questId && known.progress == held.progress && known.since <= unixNow)
            {
                stall.since = known.since;
                held.progressAt = now - std::min<uint32_t>(unixNow - known.since, 2000000) * 1000;
                break;
            }
        }

        seen.push_back(stall);
    }

    if (!seen.empty() || !stalls.empty())
    {
        std::lock_guard<std::mutex> guard(m_memoryMutex);
        m_memory[guidLow].stalls = std::move(seen);
    }
}

void BotQuest::refresh(Player& bot, QuestState& quest, uint32_t now)
{
    quest.wantedCount = 0;

    for (uint32_t i = 0; i < quest.heldCount;)
    {
        HeldQuest& held = quest.held[i];
        if (!bot.hasQuestInQuestLog(held.questId))
        {
            drop(quest, i);
            continue;
        }

        QuestPlan const& plan = m_plans[held.planIndex];
        if (const uint32_t progress = progressOf(bot, plan); progress != held.progress)
        {
            held.progress = progress;
            held.progressAt = now;
            // it goes on here: the bot stays
            quest.siteUntil = now + SiteTime;
        }

        // what is hunted first: the creatures of every objective that is still open
        for (uint32_t g = 0; g < plan.goalCount; ++g)
        {
            Goal const& goal = m_goals[plan.firstGoal + g];
            if ((goal.kind != GoalKind::Kill && goal.kind != GoalKind::Item) || isGoalDone(bot, plan, goal))
                continue;

            for (uint32_t t = 0; t < goal.targetCount && quest.wantedCount < MaxWantedCreatures; ++t)
            {
                const uint32_t creatureEntry = m_targets[goal.firstTarget + t];
                if (!isQuestTarget(quest, creatureEntry))
                    quest.wanted[quest.wantedCount++] = creatureEntry;
            }
        }

        ++i;
    }
}

bool BotQuest::canTake(Player& bot, BotState const& state, QuestPlan const& plan, bool* avoided /*= nullptr*/) const
{
    if ((plan.teams & state.plan.teamBit) == 0)
        return false;

    // a quest of about its level, with creatures it can fight
    const uint32_t level = bot.getLevel();
    if (plan.quest->min_level > level || plan.targetLevel > level + 1)
        return false;

    if (plan.level != 0 && (plan.level + LevelsBelow < level || plan.level > level + LevelsAbove))
        return false;

    // a spell of its own it does not know yet
    for (uint32_t i = 0; i < plan.goalCount; ++i)
    {
        Goal const& goal = m_goals[plan.firstGoal + i];
        if (goal.kind == GoalKind::Cast && goal.spell != 0 && goal.item == 0 && !bot.hasSpell(goal.spell))
            return false;
    }

    const auto& blacklist = state.quest.blacklist;
    if (std::find(blacklist.begin(), blacklist.end(), plan.quest->id) != blacklist.end())
        return false;

    // race, class, skill, reputation, the quests before it, not done and not in the log
    const uint32_t status = sQuestMgr.PlayerMeetsReqs(&bot, plan.quest, false);
    if (status != QuestStatus::Available && status != QuestStatus::AvailableChat)
        return false;

    // (asked last, for the quests the bot could take only)
    if (avoided != nullptr && sBotMemory.isBadQuest(plan.quest->id))
    {
        *avoided = true;
        return false;
    }

    return true;
}

// The giver of a quest for the bot. The quests that bots give up again and again are left
// out, see BotMemory.hpp: unless nothing else is there, and not for a bot that explores.
bool BotQuest::findGiver(Player& bot, BotState const& state, uint32_t& giverIndex) const
{
    if (!sBotMemory.isEnabled() || sBotMemory.explores())
        return searchGiver(bot, state, giverIndex, nullptr);

    bool avoided = false;
    if (searchGiver(bot, state, giverIndex, &avoided))
        return true;

    return avoided && searchGiver(bot, state, giverIndex, nullptr);
}

bool BotQuest::searchGiver(Player& bot, BotState const& state, uint32_t& giverIndex, bool* avoided) const
{
    const float range = worldConfig.bots.questGiverRange;
    const LocationVector centre = state.hasHome ? state.home : bot.GetPosition();
    const LocationVector own = bot.GetPosition();
    const uint32_t mapId = bot.GetMapId();

    bool found = false;
    float nearest = 0.0f;

    for (int32_t x = cellOf(centre.x - range); x <= cellOf(centre.x + range); ++x)
    {
        for (int32_t y = cellOf(centre.y - range); y <= cellOf(centre.y + range); ++y)
        {
            const auto itr = m_giverCells.find(cellKey(mapId, x, y));
            if (itr == m_giverCells.end())
                continue;

            for (const uint32_t index : itr->second)
            {
                Giver const& giver = m_givers[index];
                if ((giver.teams & state.plan.teamBit) == 0 || distance2d(giver.pos, centre) > range)
                    continue;

                const float distance = distance2d(giver.pos, own);
                if (found && distance >= nearest)
                    continue;

                if (BotWalk::isClosed(state.walk, mapId, giver.pos) || isWayDangerous(bot, state, giver.pos))
                    continue;

                for (const uint32_t planIndex : giver.plans)
                {
                    if (canTake(bot, state, m_plans[planIndex], avoided))
                    {
                        found = true;
                        nearest = distance;
                        giverIndex = index;
                        break;
                    }
                }
            }
        }
    }

    return found;
}

// true: the bot stands there. Else it was sent on its way.
bool BotQuest::goTo(Player& bot, BotState& state, uint32_t mapId, LocationVector const& target) const
{
    QuestState& quest = state.quest;
    const bool sameMap = bot.GetMapId() == mapId;
    const float distance = sameMap ? distance2d(bot.GetPosition(), target) : 0.0f;

    if (sameMap && distance <= ArriveRange)
        return true;

    // on foot or on its mount, the way it goes to a town
    if (sameMap && distance <= WalkLimit)
    {
        state.travelling = true;
        state.travelTarget = target;
        return false;
    }

    // Far away: the place becomes the place the bot lives at, and it gets there the way it
    // gets to its hunting ground, with flight masters, ships and portals.
    if (!quest.away)
    {
        quest.away = true;
        quest.groundMap = state.plan.homeMap;
        quest.ground = state.plan.home;
    }

    state.plan.homeMap = mapId;
    state.plan.home = target;
    state.hasHome = false;
    state.travel = TravelState{};
    return false;
}

bool BotQuest::step(Player& bot, BotState& state)
{
    if (!m_ready.load(std::memory_order_relaxed))
        return false;

    QuestState& quest = state.quest;
    if (!quest.decided)
    {
        // the same bots in every run
        quest.decided = true;
        quest.quester = ((bot.getGuidLow() * 2654435761u) >> 16) % 100 < worldConfig.bots.questPercent;
    }

    if (!quest.quester || !bot.isAlive() || bot.isInCombat())
        return false;

    const uint32_t now = Util::getMSTime();

    if (quest.pending)
    {
        if (!isReached(now, quest.pendingUntil))
            return true;

        // the map did not run the task (the bot changed its map): the bot decides again
        quest.pending = false;
    }

    if (useHands(bot, state, now))
        return true;

    // the quests are done here: no walk to another hunting ground in between
    if (quest.heldCount != 0 && state.travelTimer < HoldTravel)
        state.travelTimer = HoldTravel;

    if (!quest.clockSet)
    {
        quest.clockSet = true;
        quest.nextLookAt = now;
        quest.nextSearchAt = now + Util::getRandomUInt(15000);
    }

    if (!isReached(now, quest.nextLookAt))
        return false;

    quest.nextLookAt = now + LookInterval + Util::getRandomUInt(1000);

    if (!quest.synced)
        sync(bot, quest, now);

    refresh(bot, quest, now);

    // One quest at a time: the first that can be handed in, else the oldest. Only its time
    // runs, the others wait for their turn.
    uint32_t current = 0;
    bool canHandIn = false;
    for (uint32_t i = 0; i < quest.heldCount; ++i)
    {
        QuestLogEntry const* entry = bot.getQuestLogByQuestId(quest.held[i].questId);
        if (entry != nullptr && entry->canBeFinished())
        {
            current = i;
            canHandIn = true;
            break;
        }
    }

    for (uint32_t i = 0; i < quest.heldCount; ++i)
    {
        if (i != current)
            quest.held[i].progressAt = now;
    }

    // nothing moved for too long: the quest is given up
    if (quest.heldCount != 0 && now - quest.held[current].progressAt >= worldConfig.bots.questAbandonMinutes * 60000)
    {
        queueTask(bot, quest, Task::Abandon, current, now);
        return true;
    }

    // a quest is done: to who takes it
    if (canHandIn)
    {
        QuestPlan const& plan = m_plans[quest.held[current].planIndex];
        quest.atSite = false;
        quest.hasGiver = false;

        // (no way to it just now: it hunts on where it is)
        if (BotWalk::isClosed(state.walk, plan.finisherMap, plan.finisherPos))
            return false;

        if (goTo(bot, state, plan.finisherMap, plan.finisherPos))
            queueTask(bot, quest, Task::Complete, current, now);

        return true;
    }

    // Handed in far from its hunting ground. With a quest from here it stays, the place is
    // its hunting ground until it logs out. Else it goes back.
    if (quest.away)
    {
        quest.away = false;

        bool hasQuestHere = false;
        for (uint32_t i = 0; i < quest.heldCount; ++i)
        {
            Giver const& giver = m_givers[m_plans[quest.held[i].planIndex].giverIndex];
            if (giver.mapId == bot.GetMapId() && distance2d(giver.pos, bot.GetPosition()) <= WalkLimit)
            {
                hasQuestHere = true;
                break;
            }
        }

        if (!hasQuestHere)
        {
            state.plan.homeMap = quest.groundMap;
            state.plan.home = quest.ground;
            state.hasHome = false;
            state.travel = TravelState{};
            quest.atSite = false;
            quest.hasGiver = false;
            return true;
        }
    }

    // room in the log: is there a giver around with something for the bot
    if (!quest.hasGiver && quest.heldCount < worldConfig.bots.questMaxPerBot && isReached(now, quest.nextSearchAt))
    {
        if (findGiver(bot, state, quest.giverIndex))
            quest.hasGiver = true;
        else
            quest.nextSearchAt = now + SearchPause + Util::getRandomUInt(SearchPause);
    }

    if (quest.hasGiver && BotWalk::isClosed(state.walk, m_givers[quest.giverIndex].mapId, m_givers[quest.giverIndex].pos))
        quest.hasGiver = false;

    if (quest.hasGiver)
    {
        Giver const& giver = m_givers[quest.giverIndex];
        quest.atSite = false;
        if (goTo(bot, state, giver.mapId, giver.pos))
        {
            quest.hasGiver = false;
            queueTask(bot, quest, Task::Accept, quest.giverIndex, now);
        }

        return true;
    }

    return work(bot, state, now);
}

// The first objective that is open: the bot goes to where its creatures live and hunts
// there. False: it stands there (or has nothing to do), the hunt is the business of the caller.
bool BotQuest::work(Player& bot, BotState& state, uint32_t now)
{
    QuestState& quest = state.quest;

    QuestPlan const* plan = nullptr;
    Goal const* goal = nullptr;
    for (uint32_t i = 0; i < quest.heldCount && goal == nullptr; ++i)
    {
        QuestPlan const& held = m_plans[quest.held[i].planIndex];
        for (uint32_t g = 0; g < held.goalCount; ++g)
        {
            Goal const& open = m_goals[held.firstGoal + g];
            if (open.siteCount != 0 && !isGoalDone(bot, held, open))
            {
                plan = &held;
                goal = &open;
                break;
            }
        }
    }

    if (goal == nullptr)
    {
        quest.atSite = false;
        return false;
    }

    const uint32_t mapId = m_givers[plan->giverIndex].mapId;

    // on to a place it gets to unharmed, when there is one
    // (not while it is under way: a road that winds would change its mind at every bend)
    if (!quest.atSite && !state.travelling && bot.GetMapId() == mapId)
    {
        for (uint32_t i = 0; i < goal->siteCount; ++i)
        {
            LocationVector const& other = m_sites[goal->firstSite + (quest.siteCursor + i) % goal->siteCount];
            if (!BotWalk::isClosed(state.walk, mapId, other) && !isWayDangerous(bot, state, other))
            {
                quest.siteCursor += i;
                break;
            }
        }
    }

    LocationVector const& site = m_sites[goal->firstSite + quest.siteCursor % goal->siteCount];

    if (BotWalk::isClosed(state.walk, mapId, site))
    {
        quest.atSite = false;
        return false;
    }

    if (goal->kind == GoalKind::Explore)
    {
        quest.atSite = false;
        if (goTo(bot, state, mapId, site))
            queueTask(bot, quest, Task::Explore, goal->id, now);

        return true;
    }

    if (bot.GetMapId() != mapId || distance2d(bot.GetPosition(), site) > SiteRange)
    {
        quest.atSite = false;
        goTo(bot, state, mapId, site);
        return true;
    }

    if (!quest.atSite)
    {
        quest.atSite = true;
        quest.siteUntil = now + SiteTime;
        return false;
    }

    if (goal->kind != GoalKind::Kill && goal->kind != GoalKind::Item && reachFor(bot, state, *goal, now))
        return true;

    // nothing of it here any more: on to the next place where it lives
    if (isReached(now, quest.siteUntil))
    {
        ++quest.siteCursor;
        quest.atSite = false;
    }

    return false;
}

void BotQuest::queueTask(Player& bot, QuestState& quest, Task task, uint32_t value, uint32_t now) const
{
    // A quest that is taken or handed in changes the log and the items of the bot and talks
    // to an npc and its scripts. A player does this with a packet, which its map handles
    // between two updates and not in the update of the player. The same is done here.
    quest.pending = true;
    quest.pendingUntil = now + TaskTime;

    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();

    map->queueMapTask([map, guidLow, task, value]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || player->getSession() == nullptr)
            return;

        BotState* state = player->getSession()->getBotState();
        if (state == nullptr || !state->quest.pending)
            return;

        state->quest.pending = false;
        sBotQuest.runTask(*player, *state, task, value);
    });
}

void BotQuest::runTask(Player& bot, BotState& state, Task task, uint32_t value)
{
    if (!bot.isAlive())
        return;

    switch (task)
    {
        case Task::Accept:
        {
            if (value >= m_givers.size())
                return;

            Giver const& giver = m_givers[value];
            if (Object* object = findObject(bot, giver.entry, giver.isObject))
            {
                acceptFrom(bot, state, giver, *object);
            }
            else
            {
                // it is not there (dead, or only in the world for an event): not asked again in this login
                for (const uint32_t planIndex : giver.plans)
                    state.quest.blacklist.push_back(m_plans[planIndex].quest->id);
            }
            break;
        }
        case Task::Complete:
        {
            complete(bot, state, value);
            break;
        }
        case Task::Abandon:
        {
            abandon(bot, state, value);
            break;
        }
        case Task::Use:
        {
            useTarget(bot, state);
            break;
        }
        case Task::TakeLoot:
        {
            takeFromTarget(bot, state);
            break;
        }
        case Task::Explore:
        {
            // what the server does for a player whose client reports the area
            const auto* trigger = sAreaTriggerStore.lookupEntry(value);
            if (trigger != nullptr && trigger->mapId == bot.GetMapId() && distance2d(bot.GetPosition(), LocationVector(trigger->x, trigger->y, trigger->z, 0.0f)) <= ExploreRange)
                sQuestMgr.OnPlayerExploreArea(&bot, value);
            break;
        }
        default:
            break;
    }
}

Object* BotQuest::findObject(Player& bot, uint32_t entry, bool isObject) const
{
    Object* found = nullptr;
    float nearest = 0.0f;

    if (isObject)
    {
        thread_local std::vector<GameObject*> s_objects;
        s_objects.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<GameObject>(bot.GetPosition(), UseRange, s_objects);

        for (GameObject* object : s_objects)
        {
            if (object == nullptr || !object->IsInWorld() || object->getEntry() != entry || object->getGoType() != GAMEOBJECT_TYPE_QUESTGIVER)
                continue;

            const float distance = distance2d(object->GetPosition(), bot.GetPosition());
            if (found == nullptr || distance < nearest)
            {
                found = object;
                nearest = distance;
            }
        }

        return found;
    }

    thread_local std::vector<Creature*> s_creatures;
    s_creatures.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), UseRange, s_creatures);

    for (Creature* creature : s_creatures)
    {
        if (creature == nullptr || !creature->IsInWorld() || creature->getEntry() != entry || !creature->isAlive() || !creature->isQuestGiver())
            continue;

        const float distance = distance2d(creature->GetPosition(), bot.GetPosition());
        if (found == nullptr || distance < nearest)
        {
            found = creature;
            nearest = distance;
        }
    }

    return found;
}

void BotQuest::acceptFrom(Player& bot, BotState& state, Giver const& giver, Object& object)
{
    QuestState& quest = state.quest;
    const uint32_t now = Util::getMSTime();

    // The quests that bots give up again and again stay with the giver, see BotMemory.hpp:
    // unless it has no other one for the bot, and not for a bot that explores.
    bool takesAll = !sBotMemory.isEnabled() || sBotMemory.explores();
    if (!takesAll)
    {
        takesAll = true;
        for (const uint32_t planIndex : giver.plans)
        {
            bool avoided = false;
            if (canTake(bot, state, m_plans[planIndex], &avoided))
            {
                takesAll = false;
                break;
            }
        }
    }

    for (const uint32_t planIndex : giver.plans)
    {
        if (quest.heldCount >= worldConfig.bots.questMaxPerBot || quest.heldCount >= MaxHeldQuests || static_cast<uint32_t>(bot.getFreeQuestSlot()) >= bot.getMaxQuestSlots())
            break;

        QuestPlan const& plan = m_plans[planIndex];
        bool avoided = false;
        if (!canTake(bot, state, plan, takesAll ? nullptr : &avoided))
            continue;

        const uint32_t questId = plan.quest->id;

        // a creature is asked by the player whether it gives the quest, a game object is not
        if (giver.isObject && static_cast<GameObject_QuestGiver&>(object).FindQuest(questId, QUESTGIVER_QUEST_START) == nullptr)
            continue;

        // the eligibility check, the log entry, the items of the quest and the scripts: as for the packet of a client
        bot.acceptQuest(object.getGuid(), questId);

        if (bot.hasQuestInQuestLog(questId))
        {
            hold(quest, questId, planIndex, now);
            quest.held[quest.heldCount - 1].progress = progressOf(bot, plan);
            quest.held[quest.heldCount - 1].acceptedAt = std::max<uint32_t>(now, 1);
            m_accepted.fetch_add(1, std::memory_order_relaxed);
            sBotMemory.noteQuest(questId, QuestOutcome::Accepted, 0);
        }
        else
        {
            // refused for a reason the table does not know: not asked again in this login
            quest.blacklist.push_back(questId);
        }
    }

    // another giver may stand next to this one
    quest.nextSearchAt = now;
}

uint32_t BotQuest::chooseReward(Player& bot, BotState const& state, QuestProperties const& quest) const
{
    uint32_t best = 0;
    bool hasBest = false;
    bool bestIsUpgrade = false;
    uint64_t bestValue = 0;

    for (uint32_t slot = 0; slot < 6; ++slot)
    {
        ItemProperties const* properties = quest.reward_choiceitem[slot] != 0 ? sMySQLStore.getItemProperties(quest.reward_choiceitem[slot]) : nullptr;
        if (properties == nullptr)
            continue;

        // what makes the bot stronger, the best piece of it; else what the vendor pays most for
        const bool isUpgrade = worldConfig.bots.upgradeGear && Bots::isGearUpgrade(bot, state.combatRole, *properties);
        const uint64_t value = isUpgrade ? properties->ItemLevel
            : static_cast<uint64_t>(properties->SellPrice) * std::max<uint32_t>(1, quest.reward_choiceitemcount[slot]);

        if (!hasBest || (isUpgrade && !bestIsUpgrade) || (isUpgrade == bestIsUpgrade && value > bestValue))
        {
            hasBest = true;
            best = slot;
            bestIsUpgrade = isUpgrade;
            bestValue = value;
        }
    }

    return best;
}

void BotQuest::complete(Player& bot, BotState& state, uint32_t heldIndex)
{
    QuestState& quest = state.quest;
    if (heldIndex >= quest.heldCount)
        return;

    const uint32_t questId = quest.held[heldIndex].questId;
    QuestPlan const& plan = m_plans[quest.held[heldIndex].planIndex];
    QuestProperties const* properties = plan.quest;

    QuestLogEntry const* entry = bot.getQuestLogByQuestId(questId);
    if (entry == nullptr)
    {
        drop(quest, heldIndex);
        return;
    }

    if (!entry->canBeFinished())
        return;

    // who takes it has to stand here and to list the quest, as the handlers of the packets ask
    Object* object = findObject(bot, plan.finisherEntry, plan.finisherIsObject);
    bool isListed = false;
    if (object != nullptr)
    {
        if (plan.finisherIsObject)
            isListed = static_cast<GameObject_QuestGiver*>(object)->FindQuest(questId, QUESTGIVER_QUEST_END) != nullptr;
        else
            isListed = static_cast<Creature*>(object)->HasQuest(questId, QUESTGIVER_QUEST_END);
    }

    const auto failed = [&]()
    {
        // it cannot be handed in here: after some tries the quest is given up
        if (++quest.held[heldIndex].failures >= MaxHandInFailures)
            abandon(bot, state, heldIndex);
    };

    if (!isListed || sQuestMgr.CalcQuestStatus(object, &bot, properties, QUESTGIVER_QUEST_END, false) != QuestStatus::Finished)
    {
        failed();
        return;
    }

    const uint32_t rewardSlot = chooseReward(bot, state, *properties);
    if (!sQuestMgr.CanStoreReward(&bot, properties, rewardSlot))
    {
        // no room for the reward: the bot looks at its bags now, sells in a town and comes back
        state.bagTimer = 0;
        return;
    }

    // experience, money, reputation, the items: the reward function of the core
    sHookInterface.OnQuestFinished(&bot, properties, object);
    sQuestMgr.OnQuestFinished(&bot, properties, object, rewardSlot);

    if (bot.hasQuestInQuestLog(questId))
    {
        failed();
        return;
    }

    m_completed.fetch_add(1, std::memory_order_relaxed);

    // (the minutes it took, when it was taken in this login)
    const uint32_t acceptedAt = quest.held[heldIndex].acceptedAt;
    sBotMemory.noteQuest(questId, QuestOutcome::Completed, acceptedAt != 0 ? (Util::getMSTime() - acceptedAt) / 60000 : 0);
    drop(quest, heldIndex);

    // the reward may be something to wear
    state.gearTimer = 0;

    // the quests that follow, when it gives them
    if (const auto itr = m_giverByEntry.find(giverKey(plan.finisherEntry, plan.finisherIsObject)); itr != m_giverByEntry.end())
        acceptFrom(bot, state, m_givers[itr->second], *object);
}

void BotQuest::abandon(Player& bot, BotState& state, uint32_t heldIndex)
{
    QuestState& quest = state.quest;
    if (heldIndex >= quest.heldCount)
        return;

    const uint32_t questId = quest.held[heldIndex].questId;

    // what the server does when a player removes a quest from its log
    if (QuestLogEntry* entry = bot.getQuestLogByQuestId(questId))
    {
        QuestProperties const* properties = entry->getQuestProperties();

        if (const auto questScript = entry->getQuestScript())
            questScript->OnQuestCancel(&bot);

        entry->finishAndRemove();

        bot.updateAchievementCriteria(ACHIEVEMENT_CRITERIA_TYPE_QUEST_ABANDONED, static_cast<int32_t>(properties->id));

        for (const uint32_t given : properties->receive_items)
        {
            if (given != 0)
                bot.getItemInterface()->RemoveItemAmt(given, 1);
        }

        if (properties->srcitem != 0 && properties->srcitem != properties->receive_items[0])
        {
            ItemProperties const* item = sMySQLStore.getItemProperties(properties->srcitem);
            if (item != nullptr && item->QuestId != properties->id)
                bot.getItemInterface()->RemoveItemAmt(properties->srcitem, properties->srcitemcount != 0 ? properties->srcitemcount : 1);
        }

        for (uint8_t i = 0; i < MAX_REQUIRED_QUEST_ITEM; ++i)
        {
            if (properties->required_item[i] == 0)
                continue;

            ItemProperties const* item = sMySQLStore.getItemProperties(properties->required_item[i]);
            if (item != nullptr && item->Class == ITEM_CLASS_QUEST)
                bot.getItemInterface()->RemoveItemAmt(properties->required_item[i], properties->required_itemcount[i]);
        }

        bot.updateNearbyQuestGameObjects();
        sHookInterface.OnQuestCancelled(&bot, properties);
    }

    m_abandoned.fetch_add(1, std::memory_order_relaxed);
    sBotMemory.noteQuest(questId, QuestOutcome::Abandoned, 0);
    drop(quest, heldIndex);

    // not taken again, in this login and in the next ones
    quest.blacklist.push_back(questId);
    quest.atSite = false;

    std::lock_guard<std::mutex> guard(m_memoryMutex);
    m_memory[bot.getGuidLow()].blacklist.push_back(questId);
}
