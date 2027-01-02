/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "BotWorld.hpp"
#include "BotGear.hpp"

#include "Logging/Logger.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/InstanceDefines.hpp"
#include "Objects/GameObjectDefines.hpp"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Spell/Definitions/LockTypes.hpp"
#include "Spell/SpellInfo.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/MySQLStructures.h"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace Bots
{
    namespace
    {
        constexpr float CellSize = 120.0f;
        constexpr uint32_t Continents[] = { 0, 1, 530, 571 };

        // faction templates of a human and an orc: what "Alliance" and "Horde" are to a creature
        constexpr uint32_t AllianceTemplate = 1;
        constexpr uint32_t HordeTemplate = 2;

        constexpr uint32_t ServiceFlags = 0x10 | 0x80 | 0x1000 | 0x10000 | 0x20000 | 0x200000;  // trainer, vendor, armorer, innkeeper, banker, auctioneer

        // a door further away from the place in front of it belongs to another entrance
        constexpr float DoorRange = 400.0f;

        // how much more health than a normal creature the creatures of an instance may have
        constexpr uint32_t DungeonHealthFactor = 8;
        constexpr uint32_t RaidHealthFactor = 14;

        // The hardest creature of an instance has at most this many times the health of a normal
        // creature of the level for every member of the group: what a group can do in a fight
        // of some minutes.
        constexpr uint32_t BossHealthPerMember = 22;
        constexpr uint32_t DungeonMembers = 5;
        constexpr uint32_t RaidMembers = 10;

        // A raid is for a group this many levels above its creatures: an old raid, as players
        // do them. A raid of their own level is beyond bots that know none of its fights.
        constexpr uint32_t RaidLevelsAbove = 8;

        // creatures that stand this near to each other are one place of the way through an instance
        constexpr float RouteCell = 18.0f;
        constexpr float RouteFloor = 12.0f;

        // equipment
        constexpr uint32_t GearLevelSpan = 5;           // an item asks for at most this many levels less than the bot has
        constexpr uint32_t TopItemLevelMargin = 26;     // an epic item is at most this far above the usual item level of the highest level
        constexpr uint32_t AmmoStack = 1000;

        constexpr size_t KindHead = 0;
        constexpr size_t KindNeck = 1;
        constexpr size_t KindShoulders = 2;
        constexpr size_t KindBack = 3;
        constexpr size_t KindChest = 4;
        constexpr size_t KindWrists = 5;
        constexpr size_t KindHands = 6;
        constexpr size_t KindWaist = 7;
        constexpr size_t KindLegs = 8;
        constexpr size_t KindFeet = 9;
        constexpr size_t KindFinger = 10;
        constexpr size_t KindTrinket = 11;
        constexpr size_t KindMainHand = 12;
        constexpr size_t KindOffHand = 13;
        constexpr size_t KindRanged = 14;

        // the slot an item of a kind is scored for (the first one of two)
        constexpr int8_t KindSlots[] =
        {
            EQUIPMENT_SLOT_HEAD, EQUIPMENT_SLOT_NECK, EQUIPMENT_SLOT_SHOULDERS, EQUIPMENT_SLOT_BACK, EQUIPMENT_SLOT_CHEST,
            EQUIPMENT_SLOT_WRISTS, EQUIPMENT_SLOT_HANDS, EQUIPMENT_SLOT_WAIST, EQUIPMENT_SLOT_LEGS, EQUIPMENT_SLOT_FEET,
            EQUIPMENT_SLOT_FINGER1, EQUIPMENT_SLOT_TRINKET1, EQUIPMENT_SLOT_MAINHAND, EQUIPMENT_SLOT_OFFHAND, EQUIPMENT_SLOT_RANGED
        };

        // the classes a table of equipment is made for
        constexpr uint8_t TableClasses[] = { WARRIOR, PALADIN, HUNTER, ROGUE, PRIEST, DEATHKNIGHT, SHAMAN, MAGE, WARLOCK, DRUID };

        /// the kinds an item of an inventory type belongs to, returns how many (0 to 2)
        size_t kindsOf(uint32_t inventoryType, size_t kinds[2])
        {
            switch (inventoryType)
            {
                case INVTYPE_HEAD:
                    kinds[0] = KindHead;
                    return 1;
                case INVTYPE_NECK:
                    kinds[0] = KindNeck;
                    return 1;
                case INVTYPE_SHOULDERS:
                    kinds[0] = KindShoulders;
                    return 1;
                case INVTYPE_CLOAK:
                    kinds[0] = KindBack;
                    return 1;
                case INVTYPE_CHEST:
                case INVTYPE_ROBE:
                    kinds[0] = KindChest;
                    return 1;
                case INVTYPE_WRISTS:
                    kinds[0] = KindWrists;
                    return 1;
                case INVTYPE_HANDS:
                    kinds[0] = KindHands;
                    return 1;
                case INVTYPE_WAIST:
                    kinds[0] = KindWaist;
                    return 1;
                case INVTYPE_LEGS:
                    kinds[0] = KindLegs;
                    return 1;
                case INVTYPE_FEET:
                    kinds[0] = KindFeet;
                    return 1;
                case INVTYPE_FINGER:
                    kinds[0] = KindFinger;
                    return 1;
                case INVTYPE_TRINKET:
                    kinds[0] = KindTrinket;
                    return 1;
                case INVTYPE_WEAPON:
                    kinds[0] = KindMainHand;
                    kinds[1] = KindOffHand;
                    return 2;
                case INVTYPE_2HWEAPON:
                case INVTYPE_WEAPONMAINHAND:
                    kinds[0] = KindMainHand;
                    return 1;
                case INVTYPE_WEAPONOFFHAND:
                case INVTYPE_SHIELD:
                case INVTYPE_HOLDABLE:
                    kinds[0] = KindOffHand;
                    return 1;
                case INVTYPE_RANGED:
                case INVTYPE_RANGEDRIGHT:
                case INVTYPE_THROWN:
                case INVTYPE_RELIC:
                    kinds[0] = KindRanged;
                    return 1;
                default:
                    return 0;
            }
        }

        /// The heaviest kind of armor a class wears at a level (an item sub class). Whether a bot
        /// may wear an item is asked from the core, this only keeps the tables free of what a
        /// class never wears.
        uint32_t heaviestArmorFor(uint8_t classId, uint32_t level)
        {
            switch (classId)
            {
                case WARRIOR:
                case PALADIN:
                case DEATHKNIGHT:
                    return level >= 40 ? ITEM_SUBCLASS_ARMOR_PLATE_MAIL : ITEM_SUBCLASS_ARMOR_MAIL;
                case HUNTER:
                case SHAMAN:
                    return level >= 40 ? ITEM_SUBCLASS_ARMOR_MAIL : ITEM_SUBCLASS_ARMOR_LEATHER;
                case ROGUE:
                case DRUID:
                    return ITEM_SUBCLASS_ARMOR_LEATHER;
                default:
                    return ITEM_SUBCLASS_ARMOR_CLOTH;
            }
        }

        // The creatures whose death ends an encounter of an instance, from the encounter lists
        // of the core. Filled once in build(), only read after that.
        std::unordered_set<uint32_t> s_encounterBosses;

        bool isBodyArmor(ItemProperties const& item)
        {
            return item.Class == ITEM_CLASS_ARMOR && item.SubClass >= ITEM_SUBCLASS_ARMOR_CLOTH && item.SubClass <= ITEM_SUBCLASS_ARMOR_PLATE_MAIL;
        }

        constexpr float DangerCell = 50.0f;         // yards, about as far as a creature is seen from on the way
        constexpr float DangerEnds = 60.0f;         // yards at both ends of a way that are not looked at
        constexpr uint32_t DangerEliteLevels = 3;

        uint64_t dangerKey(uint32_t mapId, float x, float y)
        {
            const auto cellX = static_cast<uint16_t>(static_cast<int32_t>(std::floor(x / DangerCell)));
            const auto cellY = static_cast<uint16_t>(static_cast<int32_t>(std::floor(y / DangerCell)));
            return (static_cast<uint64_t>(mapId) << 32) | (static_cast<uint64_t>(cellX) << 16) | cellY;
        }

        struct CellKey
        {
            uint32_t mapId;
            int32_t x;
            int32_t y;

            bool operator<(CellKey const& other) const { return std::tie(mapId, x, y) < std::tie(other.mapId, other.x, other.y); }
        };

        CellKey cellOf(uint32_t mapId, LocationVector const& pos)
        {
            return { mapId, static_cast<int32_t>(std::floor(pos.x / CellSize)), static_cast<int32_t>(std::floor(pos.y / CellSize)) };
        }

        float distance2d(LocationVector const& left, LocationVector const& right)
        {
            const float dx = left.x - right.x;
            const float dy = left.y - right.y;
            return std::sqrt(dx * dx + dy * dy);
        }
    }

    void BotWorld::build(uint32_t levelCap)
    {
        if (m_ready)
            return;

        const auto* allianceTemplate = sFactionTemplateStore.lookupEntry(AllianceTemplate);
        const auto* hordeTemplate = sFactionTemplateStore.lookupEntry(HordeTemplate);
        if (allianceTemplate == nullptr || hordeTemplate == nullptr)
        {
            sLogger.failure("TestBots : the faction templates of the player races are missing, no realistic bots");
            return;
        }

        struct GrindCell
        {
            LocationVector pos;
            uint32_t count = 0;
            uint32_t level = 0;
            uint32_t teams = TeamBitAlliance | TeamBitHorde;
        };

        std::map<CellKey, GrindCell> grindCells;
        std::map<CellKey, TownSpot> townCells;

        // the spawns by entry are only needed for the quests of the bots
        const bool keepSpawns = worldConfig.bots.questsEnabled || worldConfig.bots.trainerTrips;

        for (const uint32_t mapId : Continents)
        {
            if (mapId >= sMySQLStore._creatureSpawnsStore.size() || sMapMgr.findBaseMap(mapId) == nullptr)
                continue;

            for (const auto* spawn : sMySQLStore._creatureSpawnsStore[mapId])
            {
                if (spawn == nullptr || (spawn->phase & 1) == 0)
                    continue;

                CreatureProperties const* properties = sMySQLStore.getCreatureProperties(spawn->entry);
                if (properties == nullptr || properties->isTriggerNpc)
                    continue;

                const uint32_t factionId = spawn->factionid != 0 ? spawn->factionid : properties->Faction;
                const auto* factionTemplate = sFactionTemplateStore.lookupEntry(factionId);
                if (factionTemplate == nullptr)
                    continue;

                const bool friendAlliance = factionTemplate->isFriendlyTo(*allianceTemplate) || allianceTemplate->isFriendlyTo(*factionTemplate);
                const bool friendHorde = factionTemplate->isFriendlyTo(*hordeTemplate) || hordeTemplate->isFriendlyTo(*factionTemplate);

                // where it stands: the quest table of the bots looks for givers and for what is hunted
                if (keepSpawns)
                    m_creatureSpawns.push_back({ spawn->entry, mapId, spawn->spawnPoint, (friendAlliance ? TeamBitAlliance : 0) | (friendHorde ? TeamBitHorde : 0) });

                // who attacks whom, for the ways of the quests (an elite counts as some levels more)
                if (properties->Type != UNIT_TYPE_CRITTER && properties->MaxLevel > 1)
                {
                    const uint32_t level = properties->MaxLevel + (properties->Rank != 0 ? DangerEliteLevels : 0);
                    std::array<uint8_t, 2>* danger = nullptr;
                    for (const size_t side : { size_t{ 0 }, size_t{ 1 } })
                    {
                        if (!factionTemplate->isHostileTo(side == 0 ? *allianceTemplate : *hordeTemplate))
                            continue;

                        if (danger == nullptr)
                            danger = &m_dangers[dangerKey(mapId, spawn->spawnPoint.x, spawn->spawnPoint.y)];

                        (*danger)[side] = static_cast<uint8_t>(std::min<uint32_t>(255, std::max<uint32_t>((*danger)[side], level)));
                    }
                }

                // a flight master: one stop of the flight network of its side
                if ((properties->NPCFLags & UNIT_NPC_FLAG_TAXI) != 0)
                {
                    FlightMasterSpot master;
                    master.mapId = mapId;
                    master.pos = spawn->spawnPoint;
                    master.teams = (friendAlliance ? TeamBitAlliance : 0) | (friendHorde ? TeamBitHorde : 0);
                    if (master.teams != 0)
                        m_flightMasters.push_back(master);
                }

                if ((properties->NPCFLags & ServiceFlags) != 0)
                {
                    const uint32_t teams = (friendAlliance ? TeamBitAlliance : 0) | (friendHorde ? TeamBitHorde : 0);
                    if (teams == 0)
                        continue;

                    if ((properties->NPCFLags & UNIT_NPC_FLAG_AUCTIONEER) != 0)
                    {
                        AuctioneerSpot auctioneer;
                        auctioneer.mapId = mapId;
                        auctioneer.pos = spawn->spawnPoint;
                        auctioneer.teams = teams;
                        auctioneer.entry = spawn->entry;
                        m_auctioneers.push_back(auctioneer);
                    }

                    TownSpot& town = townCells[cellOf(mapId, spawn->spawnPoint)];
                    if (town.npcCount == 0)
                    {
                        town.mapId = mapId;
                        town.pos = spawn->spawnPoint;
                        town.teams = teams;
                    }
                    else
                    {
                        town.teams &= teams;
                    }

                    ++town.npcCount;
                    if (town.points.size() < 16)
                        town.points.push_back(spawn->spawnPoint);

                    // (a vendor: what it sells is looked at later, see keepFoodVendors())
                    if ((properties->NPCFLags & 0x80) != 0 && town.vendors.size() < 48)
                        town.vendors.emplace_back(spawn->entry, spawn->spawnPoint);

                    continue;
                }

                // something to fight: a normal creature that is nobody's npc
                if (properties->NPCFLags != 0 || properties->Rank != 0 || properties->isBoss || properties->guardtype != 0)
                    continue;

                if (properties->Type == 0 || properties->Type == UNIT_TYPE_CRITTER || properties->Type == UNIT_TYPE_TOTEM || properties->Type == UNIT_TYPE_NONCOMBAT_PET)
                    continue;

                if (properties->MinLevel == 0 || properties->MinLevel > levelCap || properties->MaxHealth < 20)
                    continue;

                const uint32_t teams = (friendAlliance ? 0 : TeamBitAlliance) | (friendHorde ? 0 : TeamBitHorde);
                if (teams == 0)
                    continue;

                GrindCell& cell = grindCells[cellOf(mapId, spawn->spawnPoint)];
                if (cell.count == 0)
                {
                    cell.pos = spawn->spawnPoint;
                    cell.level = properties->MinLevel;
                }

                ++cell.count;
                cell.teams &= teams;
                cell.level = std::min(cell.level, properties->MinLevel);
            }
        }

        // the mailboxes, a bot takes the one next to the town it is in
        for (const uint32_t mapId : Continents)
        {
            if (mapId >= sMySQLStore._gameobjectSpawnsStore.size() || sMapMgr.findBaseMap(mapId) == nullptr)
                continue;

            for (const auto* spawn : sMySQLStore._gameobjectSpawnsStore[mapId])
            {
                if (spawn == nullptr || (spawn->phase & 1) == 0)
                    continue;

                GameObjectProperties const* properties = sMySQLStore.getGameObjectProperties(spawn->entry);
                if (properties == nullptr)
                    continue;

                // a board or a crate that gives or takes quests, and what a quest wants opened or used
                if (keepSpawns && (properties->type == GAMEOBJECT_TYPE_QUESTGIVER || properties->type == GAMEOBJECT_TYPE_CHEST || properties->type == GAMEOBJECT_TYPE_GOOBER))
                    m_questObjectSpawns.push_back({ spawn->entry, mapId, spawn->spawnPoint, TeamBitAlliance | TeamBitHorde });

                if (properties->type != GAMEOBJECT_TYPE_MAILBOX)
                    continue;

                MailboxSpot mailbox;
                mailbox.mapId = mapId;
                mailbox.pos = spawn->spawnPoint;
                m_mailboxes.push_back(mailbox);
            }
        }

        const auto byEntry = [](SpawnRef const& left, SpawnRef const& right) { return left.entry < right.entry; };
        std::stable_sort(m_creatureSpawns.begin(), m_creatureSpawns.end(), byEntry);
        std::stable_sort(m_questObjectSpawns.begin(), m_questObjectSpawns.end(), byEntry);

        // a town in the same cell makes the place a town, not a hunting ground
        for (const auto& [key, cell] : grindCells)
        {
            if (cell.count < 4 || cell.teams == 0 || townCells.contains(key))
                continue;

            GrindSpot spot;
            spot.mapId = key.mapId;
            spot.pos = cell.pos;
            spot.level = cell.level;
            spot.teams = cell.teams;
            m_grind.push_back(spot);
        }

        for (auto& [key, town] : townCells)
        {
            if (town.teams == 0)
                continue;

            if (town.npcCount >= 12)
                m_cities.push_back(m_towns.size());

            m_towns.push_back(std::move(town));
        }

        // What a creature that is not elite has for health at each level: the measure for what a
        // group can fight in an instance.
        std::vector<uint32_t> normalHealth(static_cast<size_t>(levelCap) + 8, 0);
        {
            std::vector<std::vector<uint32_t>> byLevel(normalHealth.size());
            for (const auto& [entry, properties] : *sMySQLStore.getCreaturePropertiesStore())
            {
                if (properties.Rank != 0 || properties.Type == UNIT_TYPE_CRITTER || properties.MaxHealth < 20 || properties.MinLevel == 0 || properties.MinLevel >= byLevel.size())
                    continue;

                byLevel[properties.MinLevel].push_back(properties.MaxHealth);
            }

            uint32_t previous = 0;
            for (size_t level = 1; level < byLevel.size(); ++level)
            {
                std::vector<uint32_t>& values = byLevel[level];
                if (values.size() >= 5)
                {
                    std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2), values.end());
                    previous = values[values.size() / 2];
                }

                normalHealth[level] = previous;
            }
        }

        uint32_t tooHard = 0;
        uint32_t noBossCount = 0;
        std::string noBossMaps;

        // dungeons: the level is the one of the creatures inside
        for (const auto& [mapId, info] : *sMySQLStore.getWorldMapInfoStore())
        {
            BaseMap* baseMap = sMapMgr.findBaseMap(mapId);
            if (baseMap == nullptr || (info.flags & WMI_INSTANCE_ENABLED) == 0)
                continue;

            const bool raid = baseMap->isRaid();
            if (!raid && !baseMap->isDungeon())
                continue;

            // its bosses: the creatures its encounters end with, on any difficulty
            for (uint8_t difficulty = 0; difficulty < 4; ++difficulty)
            {
                DungeonEncounterList const* encounters = sObjectMgr.getDungeonEncounterList(mapId, difficulty);
                if (encounters == nullptr)
                    continue;

                for (const auto& encounter : *encounters)
                {
                    if (encounter != nullptr && encounter->creditType == ENCOUNTER_CREDIT_KILL_CREATURE && encounter->creditEntry != 0)
                        s_encounterBosses.insert(encounter->creditEntry);
                }
            }

            // the way through it, also for the groups of the dungeon finder
            if (mapId < sMySQLStore._creatureSpawnsStore.size())
            {
                DungeonRoute route;
                float cell = RouteCell;
                do
                {
                    route.points.clear();
                    route.bosses = 0;

                    std::map<std::tuple<int32_t, int32_t, int32_t>, size_t> places;
                    for (const auto* spawn : sMySQLStore._creatureSpawnsStore[mapId])
                    {
                        if (spawn == nullptr)
                            continue;

                        CreatureProperties const* properties = sMySQLStore.getCreatureProperties(spawn->entry);
                        if (properties == nullptr || properties->Type == UNIT_TYPE_CRITTER || properties->isTriggerNpc || properties->MinLevel <= 1)
                            continue;

                        const LocationVector& at = spawn->spawnPoint;
                        const bool boss = properties->Rank == static_cast<uint32_t>(ELITE_WORLDBOSS) || isEncounterBoss(spawn->entry);
                        const auto key = std::make_tuple(static_cast<int32_t>(std::floor(at.x / cell)), static_cast<int32_t>(std::floor(at.y / cell)), static_cast<int32_t>(std::floor(at.z / RouteFloor)));

                        const auto [itr, isNew] = places.try_emplace(key, route.points.size());
                        if (isNew)
                        {
                            route.points.push_back({ at.x, at.y, at.z, boss, boss ? spawn->entry : 0u });
                        }
                        else if (boss && !route.points[itr->second].boss)
                        {
                            // the place of a boss is where the boss stands
                            route.points[itr->second] = { at.x, at.y, at.z, true, spawn->entry };
                        }
                    }

                    cell *= 1.4f;
                } while (route.points.size() > DungeonRoute::Limit);

                for (RoutePoint const& point : route.points)
                {
                    if (point.boss)
                        ++route.bosses;
                }

                // No boss is known for this instance: its strongest elite is taken for one. A
                // group has somewhere to go then, and with that one dead its visit is done.
                if (route.bosses == 0 && !route.points.empty())
                {
                    uint32_t strongestEntry = 0;
                    uint32_t strongestHealth = 0;
                    LocationVector strongestAt;
                    for (const auto* spawn : sMySQLStore._creatureSpawnsStore[mapId])
                    {
                        if (spawn == nullptr)
                            continue;

                        CreatureProperties const* properties = sMySQLStore.getCreatureProperties(spawn->entry);
                        if (properties == nullptr || properties->Type == UNIT_TYPE_CRITTER || properties->isTriggerNpc || properties->MinLevel <= 1)
                            continue;

                        const bool isElite = properties->Rank == static_cast<uint32_t>(ELITE_ELITE) || properties->Rank == static_cast<uint32_t>(ELITE_RAREELITE);
                        if (!isElite || properties->MaxHealth <= strongestHealth)
                            continue;

                        strongestEntry = spawn->entry;
                        strongestHealth = properties->MaxHealth;
                        strongestAt = spawn->spawnPoint;
                    }

                    if (strongestEntry != 0)
                    {
                        size_t nearest = 0;
                        float nearestDistance = 0.0f;
                        for (size_t i = 0; i < route.points.size(); ++i)
                        {
                            RoutePoint const& point = route.points[i];
                            const float distance = std::fabs(point.x - strongestAt.x) + std::fabs(point.y - strongestAt.y) + std::fabs(point.z - strongestAt.z);
                            if (i == 0 || distance < nearestDistance)
                            {
                                nearest = i;
                                nearestDistance = distance;
                            }
                        }

                        route.points[nearest] = { strongestAt.x, strongestAt.y, strongestAt.z, true, strongestEntry };
                        route.bosses = 1;
                        s_encounterBosses.insert(strongestEntry);
                    }

                    ++noBossCount;
                    noBossMaps += std::to_string(mapId) + ' ';
                }

                if (route.bosses != 0)
                    collectEvents(mapId, route.events);

                if (!route.points.empty())
                    m_routes[mapId] = std::move(route);
            }

            // a raid that asks for a quest or a key stays closed for the bots
            if (raid && (info.required_quest_A != 0 || info.required_quest_H != 0 || info.required_item != 0))
                continue;

            const auto* entrance = sMySQLStore.getMapEntranceTrigger(mapId);
            const auto* outside = sMySQLStore.getMapGoBackTrigger(mapId);
            if (entrance == nullptr || outside == nullptr || mapId >= sMySQLStore._creatureSpawnsStore.size())
                continue;

            // the door has to be on a continent
            if (std::find(std::begin(Continents), std::end(Continents), outside->mapId) == std::end(Continents))
                continue;

            // a raid for more players than a raid group of bots has
            // (the size of its smallest mode, which is the one a group of bots goes into)
            uint32_t raidPlayers = info.playerlimit;
            if (WDB::Structures::MapDifficulty const* smallest = getMapDifficultyData(mapId, InstanceDifficulty::Difficulties(0)); smallest != nullptr && smallest->maxPlayers != 0)
                raidPlayers = smallest->maxPlayers;

            if (raid && raidPlayers > std::max<uint32_t>(RaidMembers, worldConfig.bots.raidSize))
            {
                ++tooHard;
                continue;
            }

            std::vector<uint32_t> levels;
            std::vector<uint32_t> healths;
            uint32_t hardest = 0;
            for (const auto* spawn : sMySQLStore._creatureSpawnsStore[mapId])
            {
                if (spawn == nullptr)
                    continue;

                CreatureProperties const* properties = sMySQLStore.getCreatureProperties(spawn->entry);
                if (properties == nullptr || properties->MinLevel <= 1 || properties->Type == UNIT_TYPE_CRITTER || properties->isTriggerNpc)
                    continue;

                hardest = std::max(hardest, properties->MaxHealth);

                if (!properties->isBoss && !isEncounterBoss(spawn->entry))
                {
                    levels.push_back(properties->MinLevel);
                    healths.push_back(properties->MaxHealth);
                }
            }

            if (levels.size() < 10)
                continue;

            std::sort(levels.begin(), levels.end());
            std::sort(healths.begin(), healths.end());

            // Only an instance the bots can fight in with the equipment they are given: three
            // quarters of its creatures have at most eight times the health of a normal creature
            // of their level, in a raid fourteen times. That leaves out the raids for many more
            // players than a group of bots has, and those for equipment from other raids.
            {
                // (measured by the level of the group that goes there)
                const uint32_t trashHealth = healths[healths.size() * 3 / 4];
                const uint32_t normal = normalHealth[std::min<size_t>(levels[levels.size() / 2] + (raid ? RaidLevelsAbove : 0u), normalHealth.size() - 1)];
                // ... and its hardest creature, a boss, is one the group can bring down
                const uint64_t bossBudget = uint64_t{ normal } * BossHealthPerMember * (raid ? RaidMembers : DungeonMembers);
                if (normal != 0 && (trashHealth > normal * (raid ? RaidHealthFactor : DungeonHealthFactor) || hardest > bossBudget))
                {
                    ++tooHard;
                    continue;
                }
            }

            DungeonSpot dungeon;
            dungeon.mapId = mapId;
            dungeon.entrance = LocationVector(entrance->x, entrance->y, entrance->z, entrance->o);
            dungeon.outsideMapId = outside->mapId;
            dungeon.outside = LocationVector(outside->x, outside->y, outside->z, outside->o);

            // the door: the area a player walks into to get in
            if (const auto* door = sAreaTriggerStore.lookupEntry(entrance->id); door != nullptr && door->mapId == outside->mapId)
            {
                dungeon.door = LocationVector(door->x, door->y, door->z, 0.0f);
                dungeon.hasDoor = distance2d(dungeon.door, dungeon.outside) <= DoorRange;
            }
            // A dungeon: by its higher creatures, not by the middle one. The second half of a
            // dungeon stands above the first, and a group below it is seen from further away
            // and misses more.
            const uint32_t groupLevel = raid ? levels[levels.size() / 2] + RaidLevelsAbove : levels[std::min(levels.size() - 1, levels.size() * 85 / 100)] + 2u;
            dungeon.level = std::max({ groupLevel, info.minlevel, entrance->requiredLevel });
            // the creatures of the last dungeons and raids are above the highest player level
            if (dungeon.level > levelCap + (raid ? 0u : 5u))
            {
                if (raid)
                    ++tooHard;
                continue;
            }

            dungeon.level = std::min(dungeon.level, levelCap);

            if (raid)
                m_raids.push_back(dungeon);
            else
                m_dungeons.push_back(dungeon);
        }

        // which ones the bots go to, by map
        {
            std::string dungeonMaps;
            for (DungeonSpot const& dungeon : m_dungeons)
                dungeonMaps += std::to_string(dungeon.mapId) + ' ';

            std::string raidMaps;
            for (DungeonSpot const& raid : m_raids)
                raidMaps += std::to_string(raid.mapId) + ' ';

            sLogger.info("TestBots : dungeons of the bots: {}", dungeonMaps);
            sLogger.info("TestBots : raids of the bots: {}", raidMaps);
            sLogger.info("TestBots : instances whose map has no boss known: {} (their strongest elite is the aim of a group): {}", noBossCount, noBossMaps);
        }

        // what the class trainers teach
        std::set<std::pair<uint32_t, uint32_t>> classSets;
        for (const auto& [entry, properties] : *sMySQLStore.getCreaturePropertiesStore())
        {
            Trainer const* trainer = sObjectMgr.getTrainer(entry);
            if (trainer != nullptr && trainer->RequiredClass != 0 && trainer->RequiredClass < 16 && trainer->spellset_id != 0)
                classSets.insert({ trainer->RequiredClass, trainer->spellset_id });
        }

        for (const auto& [classId, spellSetId] : classSets)
        {
            const auto* spells = sObjectMgr.getTrainerSpellSetById(spellSetId);
            if (spells == nullptr)
                continue;

            for (const TrainerSpell& trainerSpell : *spells)
            {
                if (trainerSpell.isPrimaryProfession || trainerSpell.requiredSkillLine != 0)
                    continue;

                SpellInfo const* spell = trainerSpell.castRealSpell != nullptr ? trainerSpell.castRealSpell : trainerSpell.learnSpell;
                if (spell != nullptr)
                    m_classSpells[classId].push_back({ trainerSpell.requiredLevel, spell->getId() });
            }
        }

        for (auto& spells : m_classSpells)
        {
            std::sort(spells.begin(), spells.end(), [](ClassSpell const& left, ClassSpell const& right) { return std::tie(left.level, left.spellId) < std::tie(right.level, right.spellId); });
            spells.erase(std::unique(spells.begin(), spells.end(), [](ClassSpell const& left, ClassSpell const& right) { return left.spellId == right.spellId; }), spells.end());
        }

        // armor and weapons a character of a level would wear
        size_t gearCount = 0;
        for (const auto& [itemId, item] : *sMySQLStore.getItemPropertiesStore())
        {
            if (item.InventoryType == 0 || item.InventoryType >= 32 || item.Quality < 1 || item.Quality > 3)
                continue;

            if ((item.Class != 2 && item.Class != 4) || item.RequiredLevel > levelCap)
                continue;

            // level 0 items are mostly test and quest reward leftovers of any strength
            if (item.RequiredLevel == 0 && item.ItemLevel > 10)
                continue;

            m_gear[item.InventoryType].push_back({ item.RequiredLevel, itemId });
            ++gearCount;
        }

        for (auto& gear : m_gear)
            std::sort(gear.begin(), gear.end(), [](GearItem const& left, GearItem const& right) { return std::tie(left.requiredLevel, left.itemId) < std::tie(right.requiredLevel, right.itemId); });

        buildGearTables(levelCap);

        // Bots.OnlyMaps: everything happens on these continents, no dungeons, raids or battlegrounds
        if (const auto& onlyMaps = worldConfig.bots.onlyMaps; !onlyMaps.empty())
        {
            const auto allowed = [&onlyMaps](uint32_t mapId) { return std::find(onlyMaps.begin(), onlyMaps.end(), mapId) != onlyMaps.end(); };

            std::erase_if(m_grind, [&allowed](GrindSpot const& spot) { return !allowed(spot.mapId); });

            std::vector<TownSpot> towns;
            std::vector<size_t> cities;
            for (size_t i = 0; i < m_towns.size(); ++i)
            {
                if (!allowed(m_towns[i].mapId))
                    continue;

                if (std::find(m_cities.begin(), m_cities.end(), i) != m_cities.end())
                    cities.push_back(towns.size());

                towns.push_back(std::move(m_towns[i]));
            }

            m_towns = std::move(towns);
            m_cities = std::move(cities);
            m_dungeons.clear();
            m_raids.clear();
        }

        m_ready = !m_grind.empty();

        sLogger.info("TestBots : world has {} hunting grounds, {} towns ({} cities), {} dungeons, {} raids ({} instances left out as too hard), {} items to wear", m_grind.size(), m_towns.size(), m_cities.size(), m_dungeons.size(), m_raids.size(), tooHard, gearCount);
    }

    std::span<SpawnRef const> BotWorld::spawnsOf(std::vector<SpawnRef> const& spawns, uint32_t entry)
    {
        const auto first = std::lower_bound(spawns.begin(), spawns.end(), entry, [](SpawnRef const& spawn, uint32_t value) { return spawn.entry < value; });
        auto last = first;
        while (last != spawns.end() && last->entry == entry)
            ++last;

        return std::span<SpawnRef const>(first, last);
    }

    bool isCommonLock(uint32_t lockType)
    {
        switch (lockType)
        {
            case LOCKTYPE_OPEN:
            case LOCKTYPE_TREASURE:
            case LOCKTYPE_QUICK_OPEN:
            case LOCKTYPE_OPEN_TINKERING:
            case LOCKTYPE_OPEN_KNEELING:
            case LOCKTYPE_OPEN_ATTACKING:
            case LOCKTYPE_SLOW_OPEN:
                return true;
            default:
                return false;
        }
    }

    // What somebody has to talk to or to press in an instance. Not who sells, teaches or heals,
    // not what belongs to a quest or is only read, and nothing that asks for a key or a trade.
    void BotWorld::collectEvents(uint32_t mapId, std::vector<EventPoint>& events) const
    {
        constexpr uint32_t Services = UNIT_NPC_FLAG_VENDOR | UNIT_NPC_FLAG_TRAINER | UNIT_NPC_FLAG_TAXI | UNIT_NPC_FLAG_SPIRITHEALER
            | UNIT_NPC_FLAG_SPIRITGUIDE | UNIT_NPC_FLAG_INNKEEPER | UNIT_NPC_FLAG_BANKER | UNIT_NPC_FLAG_AUCTIONEER;

        for (const auto* spawn : sMySQLStore._creatureSpawnsStore[mapId])
        {
            CreatureProperties const* properties = spawn != nullptr ? sMySQLStore.getCreatureProperties(spawn->entry) : nullptr;
            if (properties == nullptr || (properties->NPCFLags & UNIT_NPC_FLAG_GOSSIP) == 0 || (properties->NPCFLags & Services) != 0)
                continue;

            if (events.size() < DungeonRoute::EventLimit)
                events.push_back({ spawn->entry, false, spawn->spawnPoint });
        }

        if (mapId >= sMySQLStore._gameobjectSpawnsStore.size())
            return;

        for (const auto* spawn : sMySQLStore._gameobjectSpawnsStore[mapId])
        {
            GameObjectProperties const* properties = spawn != nullptr ? sMySQLStore.getGameObjectProperties(spawn->entry) : nullptr;
            if (properties == nullptr || (properties->type != GAMEOBJECT_TYPE_BUTTON && properties->type != GAMEOBJECT_TYPE_GOOBER))
                continue;

            if (properties->type == GAMEOBJECT_TYPE_GOOBER && (properties->goober.quest_id != 0 || properties->goober.page_id != 0))
                continue;

            bool isOpen = true;
            if (const auto* lock = properties->getLockId() != 0 ? sLockStore.lookupEntry(properties->getLockId()) : nullptr; lock != nullptr)
            {
                for (uint8_t i = 0; i < LOCK_NUM_CASES; ++i)
                    isOpen &= lock->locktype[i] == 0 || (lock->locktype[i] == LOCK_KEY_SKILL && isCommonLock(lock->lockmisc[i]));
            }

            if (isOpen && events.size() < DungeonRoute::EventLimit)
                events.push_back({ spawn->entry, true, spawn->spawnPoint });
        }
    }

    bool BotWorld::leadsThroughDanger(uint32_t mapId, LocationVector const& from, LocationVector const& to, uint32_t maxLevel, uint32_t teamBit) const
    {
        const float length = distance2d(from, to);
        const size_t side = teamBit == TeamBitAlliance ? 0 : 1;
        for (float at = DangerEnds; at < length - DangerEnds; at += DangerCell * 0.5f)
        {
            const float part = at / length;
            const auto cell = m_dangers.find(dangerKey(mapId, from.x + (to.x - from.x) * part, from.y + (to.y - from.y) * part));
            if (cell != m_dangers.end() && cell->second[side] > maxLevel)
                return true;
        }

        return false;
    }

    void BotWorld::releaseSpawnLists()
    {
        std::vector<SpawnRef>().swap(m_creatureSpawns);
        std::vector<SpawnRef>().swap(m_questObjectSpawns);
    }

    GrindSpot const* BotWorld::pickGrind(uint32_t teamBit, std::mt19937& rng, int32_t mapId /*= -1*/) const
    {
        if (m_grind.empty())
            return nullptr;

        for (int attempt = 0; attempt < (mapId < 0 ? 64 : 2000); ++attempt)
        {
            GrindSpot const& spot = m_grind[rng() % m_grind.size()];
            if ((spot.teams & teamBit) != 0 && (mapId < 0 || spot.mapId == static_cast<uint32_t>(mapId)))
                return &spot;
        }

        return nullptr;
    }

    GrindSpot const* BotWorld::pickGrindNear(uint32_t mapId, LocationVector const& pos, uint32_t level, uint32_t teamBit, std::mt19937& rng) const
    {
        GrindSpot const* found = nullptr;
        uint32_t seen = 0;

        for (GrindSpot const& spot : m_grind)
        {
            if (spot.mapId != mapId || (spot.teams & teamBit) == 0)
                continue;

            if (spot.level > level + 1 || spot.level + 4 < level)
                continue;

            const float distance = distance2d(spot.pos, pos);
            if (distance < 100.0f || distance > 900.0f)
                continue;

            // one of them, each with the same chance
            ++seen;
            if (rng() % seen == 0)
                found = &spot;
        }

        return found;
    }

    GrindSpot const* BotWorld::nearestGrind(uint32_t mapId, LocationVector const& pos, uint32_t level, uint32_t teamBit) const
    {
        GrindSpot const* found = nullptr;
        float best = 0.0f;

        for (GrindSpot const& spot : m_grind)
        {
            if (spot.mapId != mapId || (spot.teams & teamBit) == 0 || spot.level > level + 1 || spot.level + 4 < level)
                continue;

            const float distance = distance2d(spot.pos, pos);
            if (distance < 100.0f || (found != nullptr && distance >= best) || leadsThroughDanger(mapId, pos, spot.pos, level + 4, teamBit))
                continue;

            best = distance;
            found = &spot;
        }

        return found;
    }

    TownSpot const* BotWorld::pickCity(uint32_t teamBit, std::mt19937& rng, int32_t mapId /*= -1*/) const
    {
        if (m_cities.empty())
            return nullptr;

        for (int attempt = 0; attempt < (mapId < 0 ? 64 : 500); ++attempt)
        {
            TownSpot const& town = m_towns[m_cities[rng() % m_cities.size()]];
            if ((town.teams & teamBit) != 0 && (mapId < 0 || town.mapId == static_cast<uint32_t>(mapId)))
                return &town;
        }

        return nullptr;
    }

    FoodVendorSpot const* BotWorld::nearestFoodVendor(uint32_t mapId, LocationVector const& pos, uint32_t teamBit, float maxDistance, uint32_t level, bool wantsFood, bool wantsDrink) const
    {
        // (a vendor that has only one of two kinds wanted counts as this much further away)
        constexpr float OneKindOnly = 400.0f;

        FoodVendorSpot const* found = nullptr;
        float best = maxDistance + OneKindOnly;

        for (TownSpot const& town : m_towns)
        {
            if (town.mapId != mapId || (town.teams & teamBit) == 0 || town.foodPoints.empty())
                continue;

            // (a town is a few hundred yards wide)
            if (distance2d(town.pos, pos) > maxDistance + 600.0f)
                continue;

            for (FoodVendorSpot const& vendor : town.foodPoints)
            {
                const bool hasFood = wantsFood && vendor.foodLevel <= level;
                const bool hasDrink = wantsDrink && vendor.drinkLevel <= level;
                if (!hasFood && !hasDrink)
                    continue;

                const float distance = distance2d(vendor.pos, pos);
                if (distance > maxDistance)
                    continue;

                const float score = distance + ((wantsFood && !hasFood) || (wantsDrink && !hasDrink) ? OneKindOnly : 0.0f);
                if (score < best)
                {
                    best = score;
                    found = &vendor;
                }
            }
        }

        return found;
    }

    void BotWorld::keepFoodVendors(bool (*sells)(uint32_t entry, uint32_t& foodLevel, uint32_t& drinkLevel))
    {
        size_t count = 0;
        for (TownSpot& town : m_towns)
        {
            for (const auto& [entry, pos] : town.vendors)
            {
                FoodVendorSpot vendor;
                vendor.pos = pos;
                if (town.foodPoints.size() < 12 && sells(entry, vendor.foodLevel, vendor.drinkLevel))
                    town.foodPoints.push_back(vendor);
            }

            town.vendors.clear();
            town.vendors.shrink_to_fit();

            if (!town.foodPoints.empty())
                ++count;
        }

        sLogger.info("TestBots : food: {} of {} towns have a vendor of food or drink", count, m_towns.size());
    }

    TownSpot const* BotWorld::nearestTown(uint32_t mapId, LocationVector const& pos, uint32_t teamBit, float maxDistance) const
    {
        TownSpot const* found = nullptr;
        float best = maxDistance;

        for (TownSpot const& town : m_towns)
        {
            if (town.mapId != mapId || (town.teams & teamBit) == 0)
                continue;

            const float distance = distance2d(town.pos, pos);
            if (distance < best)
            {
                best = distance;
                found = &town;
            }
        }

        return found;
    }

    uint32_t BotWorld::teamsAround(uint32_t mapId, LocationVector const& pos, float range) const
    {
        uint32_t teams = TeamBitAlliance | TeamBitHorde;

        for (TownSpot const& town : m_towns)
        {
            if (town.mapId == mapId && distance2d(town.pos, pos) < range)
                teams &= town.teams;
        }

        return teams;
    }

    DungeonSpot const* BotWorld::pickRaid(std::mt19937& rng) const
    {
        return m_raids.empty() ? nullptr : &m_raids[rng() % m_raids.size()];
    }

    bool BotWorld::isEncounterBoss(uint32_t entry)
    {
        return s_encounterBosses.find(entry) != s_encounterBosses.end();
    }

    bool BotWorld::hasDungeon(uint32_t mapId) const
    {
        return std::any_of(m_dungeons.begin(), m_dungeons.end(), [mapId](DungeonSpot const& dungeon) { return dungeon.mapId == mapId; });
    }

    DungeonSpot const* BotWorld::pickDungeon(std::mt19937& rng) const
    {
        return m_dungeons.empty() ? nullptr : &m_dungeons[rng() % m_dungeons.size()];
    }

    void BotWorld::prepareCharacter(Player& player, uint32_t level) const
    {
        if (level == 0)
            return;

        if (player.getLevel() != level && sObjectMgr.getLevelInfo(player.getRace(), player.getClass(), level) != nullptr)
            player.applyLevelInfo(level);

        const uint32_t reached = player.getLevel();

        if (player.getClass() < 16)
        {
            for (ClassSpell const& classSpell : m_classSpells[player.getClass()])
            {
                if (classSpell.level > reached)
                    break;

                if (!player.hasSpell(classSpell.spellId))
                    player.addSpell(classSpell.spellId);
            }
        }

        // weapon and defense skills as if the character had fought its way up
        player.advanceAllSkills(static_cast<uint16_t>(std::min<uint32_t>(reached * 5, 450)));

        player.calcExpertise();
        player.setFullHealthMana();
    }

    void BotWorld::equipPlain(Player& player, uint32_t level) const
    {
        ItemInterface* items = player.getItemInterface();
        if (items == nullptr)
            return;

        const uint32_t lowest = level > 8 ? level - 6 : 0;

        // the best of a few items of the level that the character may wear, for one slot
        const auto choose = [&](std::initializer_list<uint32_t> inventoryTypes, bool weapon) -> ItemProperties const*
        {
            ItemProperties const* best = nullptr;
            uint32_t bestScore = 0;

            for (const uint32_t inventoryType : inventoryTypes)
            {
                const auto& gear = m_gear[inventoryType];
                const auto first = std::lower_bound(gear.begin(), gear.end(), lowest, [](GearItem const& item, uint32_t value) { return item.requiredLevel < value; });
                const auto last = std::upper_bound(gear.begin(), gear.end(), level, [](uint32_t value, GearItem const& item) { return value < item.requiredLevel; });
                const size_t count = static_cast<size_t>(last - first);
                if (count == 0)
                    continue;

                const size_t tries = std::min<size_t>(count, 40);
                const size_t start = static_cast<size_t>(player.getGuidLow()) * 7919u;

                for (size_t i = 0; i < tries; ++i)
                {
                    GearItem const& candidate = *(first + static_cast<std::ptrdiff_t>((start + i * 31u) % count));
                    ItemProperties const* properties = sMySQLStore.getItemProperties(candidate.itemId);
                    if (properties == nullptr)
                        continue;

                    const int8_t slot = items->GetItemSlotByType(properties);
                    if (slot < 0 || slot >= EQUIPMENT_SLOT_END)
                        continue;

                    if (weapon && slot != EQUIPMENT_SLOT_MAINHAND)
                        continue;

                    if (items->CanEquipItemInSlot(INVENTORY_SLOT_NOT_SET, slot, properties, true, true) != 0)
                        continue;

                    // armor: the heaviest kind the class wears. Weapons: the strongest.
                    const uint32_t score = 1 + (weapon ? properties->ItemLevel * 2 + (inventoryType == INVTYPE_2HWEAPON ? 3 : 0) : properties->Armor);
                    if (score > bestScore)
                    {
                        bestScore = score;
                        best = properties;
                    }
                }
            }

            return best;
        };

        const auto wear = [&](ItemProperties const* properties)
        {
            if (properties == nullptr)
                return;

            const int8_t slot = items->GetItemSlotByType(properties);
            if (slot < 0 || slot >= EQUIPMENT_SLOT_END)
                return;

            if (Item* worn = items->GetInventoryItem(slot))
            {
                if (worn->getItemProperties() != nullptr && worn->getItemProperties()->RequiredLevel + 6 >= level && worn->getItemProperties()->Quality >= 1 && level > 8)
                    return;     // good enough

                items->SafeFullRemoveItemFromSlot(INVENTORY_SLOT_NOT_SET, slot);
            }

            auto item = sObjectMgr.createItem(properties->ItemId, &player);
            if (item == nullptr)
                return;

            item->setStackCount(1);
            items->SafeAddItem(std::move(item), INVENTORY_SLOT_NOT_SET, slot);
        };

        wear(choose({ INVTYPE_HEAD }, false));
        wear(choose({ INVTYPE_SHOULDERS }, false));
        wear(choose({ INVTYPE_CHEST, INVTYPE_ROBE }, false));
        wear(choose({ INVTYPE_WAIST }, false));
        wear(choose({ INVTYPE_LEGS }, false));
        wear(choose({ INVTYPE_FEET }, false));
        wear(choose({ INVTYPE_WRISTS }, false));
        wear(choose({ INVTYPE_HANDS }, false));
        wear(choose({ INVTYPE_CLOAK }, false));

        if (ItemProperties const* weapon = choose({ INVTYPE_2HWEAPON, INVTYPE_WEAPON, INVTYPE_WEAPONMAINHAND }, true))
        {
            // a two-hander does not go with what is in the other hand
            if (weapon->InventoryType == INVTYPE_2HWEAPON && items->GetInventoryItem(EQUIPMENT_SLOT_OFFHAND) != nullptr)
                items->SafeFullRemoveItemFromSlot(INVENTORY_SLOT_NOT_SET, EQUIPMENT_SLOT_OFFHAND);

            wear(weapon);
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Equipment
    //
    // For every class, role, slot and level the items that are worth most to such a character,
    // by the score of BotGear. Made once, so that a bot is equipped with a few looks into a
    // table.

    void BotWorld::buildGearTables(uint32_t levelCap)
    {
        m_levelCap = levelCap;
        const size_t levels = static_cast<size_t>(levelCap) + 1;

        // what can be worn, by slot, and the item levels that go with a required level
        std::vector<ItemProperties const*> byKind[GearKinds];
        std::vector<std::vector<uint32_t>> itemLevels(levels);

        for (const auto& [itemId, item] : *sMySQLStore.getItemPropertiesStore())
        {
            if (item.RequiredLevel > levelCap)
                continue;

            // arrows and bullets a vendor sells, for who shoots
            if (item.Class == ITEM_CLASS_PROJECTILE)
            {
                if (item.Quality <= 1 && (item.SubClass == ITEM_SUBCLASS_PROJECTILE_ARROW || item.SubClass == ITEM_SUBCLASS_PROJECTILE_BULLET))
                    m_ammo[item.SubClass == ITEM_SUBCLASS_PROJECTILE_ARROW ? 0 : 1].push_back({ item.RequiredLevel, itemId });
                continue;
            }

            if ((item.Class != ITEM_CLASS_WEAPON && item.Class != ITEM_CLASS_ARMOR) || item.Quality < 2 || item.Quality > 4 || item.RequiredLevel == 0)
                continue;

            // nothing that asks for a profession, a reputation or a rank
            if (item.RequiredSkill != 0 || item.RequiredFaction != 0 || item.RequiredPlayerRank1 != 0 || item.RequiredPlayerRank2 != 0)
                continue;

            size_t kinds[2] = {};
            const size_t kindCount = kindsOf(item.InventoryType, kinds);
            for (size_t i = 0; i < kindCount; ++i)
                byKind[kinds[i]].push_back(&item);

            if (kindCount != 0 && item.Quality <= 3)
                itemLevels[item.RequiredLevel].push_back(item.ItemLevel);
        }

        for (auto& ammo : m_ammo)
            std::sort(ammo.begin(), ammo.end(), [](GearItem const& left, GearItem const& right) { return std::tie(left.requiredLevel, left.itemId) < std::tie(right.requiredLevel, right.itemId); });

        // An item far above the usual item level of its required level is left out: a leftover
        // of a test, or an item for somebody else.
        std::vector<uint32_t> saneItemLevel(levels, 0);
        uint32_t usual = 0;
        for (size_t level = 1; level < levels; ++level)
        {
            std::vector<uint32_t>& values = itemLevels[level];
            if (!values.empty())
            {
                std::nth_element(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2), values.end());
                usual = values[values.size() / 2];
            }

            saneItemLevel[level] = usual * 13 / 10 + 10;
        }

        // (usual is now the one of the highest level)
        const uint32_t topItemLevel = usual + TopItemLevelMargin;

        m_gearTable.assign(GearClasses * GearRoles * GearKinds * levels, GearList{});
        m_gearTableTop.assign(GearClasses * GearRoles * GearKinds, GearList{});

        struct Candidate
        {
            uint32_t requiredLevel;
            float score;
            ItemProperties const* item;
        };
        std::vector<Candidate> candidates;
        std::vector<Candidate> window;

        const auto byWorth = [](Candidate const& left, Candidate const& right)
        {
            if (left.score > right.score)
                return true;
            if (left.score < right.score)
                return false;

            return left.item->ItemId < right.item->ItemId;
        };

        const auto fill = [&window, &byWorth](GearList& list)
        {
            const size_t count = std::min(window.size(), list.size());
            std::partial_sort(window.begin(), window.begin() + static_cast<std::ptrdiff_t>(count), window.end(), byWorth);
            for (size_t i = 0; i < count; ++i)
                list[i] = window[i].item->ItemId;
        };

        for (const uint8_t classId : TableClasses)
        {
            const uint32_t classArmor = heaviestArmorFor(classId, levelCap);

            for (size_t role = 0; role < GearRoles; ++role)
            {
                const CombatRole combatRole = static_cast<CombatRole>(role);

                for (size_t kind = 0; kind < GearKinds; ++kind)
                {
                    candidates.clear();
                    for (ItemProperties const* item : byKind[kind])
                    {
                        if (item->AllowableClass > 0 && (item->AllowableClass & (int64_t{ 1 } << (classId - 1))) == 0)
                            continue;

                        if (isBodyArmor(*item) && item->SubClass > classArmor)
                            continue;

                        const float score = Bots::gearScore(classId, combatRole, classArmor, *item, KindSlots[kind]);
                        if (score > 0.0f)
                            candidates.push_back({ item->RequiredLevel, score, item });
                    }

                    std::sort(candidates.begin(), candidates.end(), [](Candidate const& left, Candidate const& right) { return left.requiredLevel < right.requiredLevel; });

                    const size_t base = (static_cast<size_t>(classId) * GearRoles + role) * GearKinds + kind;

                    for (uint32_t level = 1; level <= levelCap; ++level)
                    {
                        const uint32_t lowest = level > GearLevelSpan ? level - GearLevelSpan : 1;
                        const uint32_t armor = heaviestArmorFor(classId, level);

                        const auto first = std::lower_bound(candidates.begin(), candidates.end(), lowest, [](Candidate const& candidate, uint32_t value) { return candidate.requiredLevel < value; });
                        const auto last = std::upper_bound(candidates.begin(), candidates.end(), level, [](uint32_t value, Candidate const& candidate) { return value < candidate.requiredLevel; });

                        // uncommon and rare items
                        window.clear();
                        for (auto itr = first; itr != last; ++itr)
                        {
                            if (itr->item->Quality > 3 || itr->item->ItemLevel > saneItemLevel[itr->requiredLevel])
                                continue;

                            if (isBodyArmor(*itr->item) && itr->item->SubClass > armor)
                                continue;

                            window.push_back(*itr);
                        }

                        fill(m_gearTable[base * levels + level]);

                        // the highest level: epic items of a modest item level too
                        if (level == levelCap)
                        {
                            window.clear();
                            for (auto itr = first; itr != last; ++itr)
                            {
                                if (itr->item->ItemLevel <= (itr->item->Quality > 3 ? topItemLevel : saneItemLevel[itr->requiredLevel]))
                                    window.push_back(*itr);
                            }

                            fill(m_gearTableTop[base]);
                        }
                    }
                }
            }
        }
    }

    DungeonRoute const* BotWorld::routeOf(uint32_t mapId) const
    {
        const auto itr = m_routes.find(mapId);
        return itr != m_routes.end() ? &itr->second : nullptr;
    }

    BotWorld::GearList const* BotWorld::gearChoices(uint8_t classId, CombatRole role, size_t kind, uint32_t level, bool top) const
    {
        if (m_gearTable.empty() || classId >= GearClasses || kind >= GearKinds || level == 0 || static_cast<size_t>(role) >= GearRoles)
            return nullptr;

        if (std::find(std::begin(TableClasses), std::end(TableClasses), classId) == std::end(TableClasses))
            return nullptr;

        const size_t base = (static_cast<size_t>(classId) * GearRoles + static_cast<size_t>(role)) * GearKinds + kind;
        if (top)
            return &m_gearTableTop[base];

        return &m_gearTable[base * (static_cast<size_t>(m_levelCap) + 1) + std::min(level, m_levelCap)];
    }

    void BotWorld::equip(Player& player, CombatRole role, GearTier tier) const
    {
        ItemInterface* items = player.getItemInterface();
        if (items == nullptr)
            return;

        const uint32_t level = player.getLevel();
        const uint8_t classId = player.getClass();

        // a class without a table, and the first levels where next to nothing has stats: by armor
        if (level < 10 || gearChoices(classId, role, KindHead, level, false) == nullptr)
        {
            equipPlain(player, level);
            return;
        }

        const uint32_t armor = heaviestArmorFor(classId, level);
        const bool top = tier == GearTier::TopRaid && level >= m_levelCap;

        // a bot of the world takes one of the three best by its guid: not all of a class look alike
        const uint32_t variety = tier == GearTier::World ? player.getGuidLow() % 3 : 0;

        // Puts the best item of the table into the slot that the core lets the bot wear there.
        // What it wears stays when it is as good. Returns the item in the slot afterwards.
        const auto wear = [&](size_t kind, int8_t slot, uint32_t otherItemId) -> uint32_t
        {
            Item* worn = items->GetInventoryItem(slot);
            ItemProperties const* wornProperties = worn != nullptr ? worn->getItemProperties() : nullptr;
            const uint32_t wornId = wornProperties != nullptr ? wornProperties->ItemId : 0;

            ItemProperties const* chosen = nullptr;
            if (GearList const* choices = gearChoices(classId, role, kind, level, top))
            {
                uint32_t skip = variety;
                for (const uint32_t itemId : *choices)
                {
                    if (itemId == 0)
                        break;

                    // (the same ring twice)
                    if (itemId == otherItemId)
                        continue;

                    ItemProperties const* properties = sMySQLStore.getItemProperties(itemId);
                    if (properties == nullptr || items->CanEquipItemInSlot(INVENTORY_SLOT_NOT_SET, slot, properties, true, true) != 0)
                        continue;

                    chosen = properties;
                    if (skip == 0)
                        break;

                    --skip;
                }
            }

            if (chosen == nullptr || chosen->ItemId == wornId)
                return wornId;

            if (wornProperties != nullptr && Bots::gearScore(classId, role, armor, *wornProperties, slot) >= Bots::gearScore(classId, role, armor, *chosen, slot))
                return wornId;

            auto item = sObjectMgr.createItem(chosen->ItemId, &player);
            if (item == nullptr)
                return wornId;

            if (worn != nullptr)
                items->SafeFullRemoveItemFromSlot(INVENTORY_SLOT_NOT_SET, slot);

            item->setStackCount(1);
            items->SafeAddItem(std::move(item), INVENTORY_SLOT_NOT_SET, slot);
            return chosen->ItemId;
        };

        wear(KindHead, EQUIPMENT_SLOT_HEAD, 0);
        wear(KindNeck, EQUIPMENT_SLOT_NECK, 0);
        wear(KindShoulders, EQUIPMENT_SLOT_SHOULDERS, 0);
        wear(KindBack, EQUIPMENT_SLOT_BACK, 0);
        wear(KindChest, EQUIPMENT_SLOT_CHEST, 0);
        wear(KindWrists, EQUIPMENT_SLOT_WRISTS, 0);
        wear(KindHands, EQUIPMENT_SLOT_HANDS, 0);
        wear(KindWaist, EQUIPMENT_SLOT_WAIST, 0);
        wear(KindLegs, EQUIPMENT_SLOT_LEGS, 0);
        wear(KindFeet, EQUIPMENT_SLOT_FEET, 0);
        wear(KindFinger, EQUIPMENT_SLOT_FINGER2, wear(KindFinger, EQUIPMENT_SLOT_FINGER1, 0));
        wear(KindTrinket, EQUIPMENT_SLOT_TRINKET2, wear(KindTrinket, EQUIPMENT_SLOT_TRINKET1, 0));

        // A two-handed weapon does not go with what is in the other hand: the weapon first, then
        // the other hand when it is free.
        {
            GearList const* choices = gearChoices(classId, role, KindMainHand, level, top);
            ItemProperties const* best = choices != nullptr && (*choices)[0] != 0 ? sMySQLStore.getItemProperties((*choices)[0]) : nullptr;
            if (best != nullptr && best->InventoryType == INVTYPE_2HWEAPON && items->GetInventoryItem(EQUIPMENT_SLOT_OFFHAND) != nullptr
                && items->CanEquipItemInSlot(INVENTORY_SLOT_NOT_SET, EQUIPMENT_SLOT_MAINHAND, best, true, true) == 0)
                items->SafeFullRemoveItemFromSlot(INVENTORY_SLOT_NOT_SET, EQUIPMENT_SLOT_OFFHAND);
        }

        wear(KindMainHand, EQUIPMENT_SLOT_MAINHAND, 0);

        Item* mainHand = items->GetInventoryItem(EQUIPMENT_SLOT_MAINHAND);
        const bool isTwoHanded = mainHand != nullptr && mainHand->getItemProperties() != nullptr && mainHand->getItemProperties()->InventoryType == INVTYPE_2HWEAPON;
        if (isTwoHanded)
        {
            if (items->GetInventoryItem(EQUIPMENT_SLOT_OFFHAND) != nullptr)
                items->SafeFullRemoveItemFromSlot(INVENTORY_SLOT_NOT_SET, EQUIPMENT_SLOT_OFFHAND);
        }
        else
        {
            wear(KindOffHand, EQUIPMENT_SLOT_OFFHAND, 0);
        }

        wear(KindRanged, EQUIPMENT_SLOT_RANGED, 0);

        // who shoots needs something to shoot with: the best a vendor sells for its level
        Item* ranged = items->GetInventoryItem(EQUIPMENT_SLOT_RANGED);
        const uint32_t ammoType = ranged != nullptr && ranged->getItemProperties() != nullptr ? ranged->getItemProperties()->AmmoType : 0;
        if (ammoType == ITEM_SUBCLASS_PROJECTILE_ARROW || ammoType == ITEM_SUBCLASS_PROJECTILE_BULLET)
        {
            const std::vector<GearItem>& ammo = m_ammo[ammoType == ITEM_SUBCLASS_PROJECTILE_ARROW ? 0 : 1];
            const auto last = std::upper_bound(ammo.begin(), ammo.end(), level, [](uint32_t value, GearItem const& item) { return value < item.requiredLevel; });
            if (last != ammo.begin())
            {
                const uint32_t ammoId = (last - 1)->itemId;
                if (items->GetItemCount(ammoId) < AmmoStack / 5)
                    items->AddItemById(ammoId, AmmoStack, 0);

                if (player.getAmmoId() != ammoId)
                    player.setAmmoId(ammoId);
            }
        }
    }
}
