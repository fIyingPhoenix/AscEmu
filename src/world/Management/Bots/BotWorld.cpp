/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "BotWorld.hpp"

#include "Logging/Logger.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Objects/GameObjectDefines.hpp"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Spell/SpellInfo.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/MySQLStructures.h"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>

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
        const bool keepSpawns = worldConfig.bots.questsEnabled;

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

                // a board or a crate that gives or takes quests
                if (keepSpawns && properties->type == GAMEOBJECT_TYPE_QUESTGIVER)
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

        // dungeons: the level is the one of the creatures inside
        for (const auto& [mapId, info] : *sMySQLStore.getWorldMapInfoStore())
        {
            BaseMap* baseMap = sMapMgr.findBaseMap(mapId);
            if (baseMap == nullptr || (info.flags & WMI_INSTANCE_ENABLED) == 0)
                continue;

            const bool raid = baseMap->isRaid();
            if (!raid && !baseMap->isDungeon())
                continue;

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

            std::vector<uint32_t> levels;
            for (const auto* spawn : sMySQLStore._creatureSpawnsStore[mapId])
            {
                if (spawn == nullptr)
                    continue;

                if (CreatureProperties const* properties = sMySQLStore.getCreatureProperties(spawn->entry); properties != nullptr && !properties->isBoss && properties->MinLevel > 1)
                    levels.push_back(properties->MinLevel);
            }

            if (levels.size() < 10)
                continue;

            std::sort(levels.begin(), levels.end());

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
            dungeon.level = std::max({ levels[levels.size() / 2] + 2, info.minlevel, entrance->requiredLevel });
            // the creatures of the last dungeons and raids are above the highest player level
            if (dungeon.level > levelCap + 5)
                continue;

            dungeon.level = std::min(dungeon.level, levelCap);

            if (raid)
                m_raids.push_back(dungeon);
            else
                m_dungeons.push_back(dungeon);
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

        sLogger.info("TestBots : world has {} hunting grounds, {} towns ({} cities), {} dungeons, {} raids, {} items to wear", m_grind.size(), m_towns.size(), m_cities.size(), m_dungeons.size(), m_raids.size(), gearCount);
    }

    std::span<SpawnRef const> BotWorld::spawnsOf(std::vector<SpawnRef> const& spawns, uint32_t entry)
    {
        const auto first = std::lower_bound(spawns.begin(), spawns.end(), entry, [](SpawnRef const& spawn, uint32_t value) { return spawn.entry < value; });
        auto last = first;
        while (last != spawns.end() && last->entry == entry)
            ++last;

        return std::span<SpawnRef const>(first, last);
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

        equip(player, reached);

        player.calcExpertise();
        player.setFullHealthMana();
    }

    void BotWorld::equip(Player& player, uint32_t level) const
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
}
