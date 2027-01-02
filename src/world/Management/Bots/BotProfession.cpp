/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotProfession.hpp"
#include "BotGear.hpp"
#include "BotMgr.hpp"

#include "Logging/Logger.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/Loot/Loot.hpp"
#include "Management/Loot/LootMgr.hpp"
#include "Management/Loot/LootTemplate.hpp"
#include "Management/ObjectMgr.hpp"
#include "Management/Skill.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Container.hpp"
#include "Objects/GameObject.h"
#include "Objects/GameObjectDefines.hpp"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Server/ClientProtocol.hpp"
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
#include "Storage/MySQLStructures.h"
#include "Storage/WDB/WDBDefines.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <set>
#include <tuple>
#include <utility>

using namespace Bots;

namespace
{
    constexpr float ReagentDropPercent = 8.0f;      // a creature that drops it less often is not hunted for it
    constexpr uint32_t MissingTime = 300000;        // ms between two looks at what the recipes need
    constexpr uint32_t RecipesAhead = 4;            // recipes of each profession the bot hunts for

    constexpr uint32_t MoveIdProfession = 0xB075;

    // the bot stands this close to a node or a corpse before it casts on it
    constexpr float UseRange = 3.5f;
    // ... and stops this far in front of it
    constexpr float StopBefore = 1.5f;
    // ... and takes the loot when it still stands this close
    constexpr float LootRange = 10.0f;
    // a node higher above or deeper below the bot than this is on another level of the land
    constexpr float MaxHeightDifference = 15.0f;
    // a node under more water than this is left alone
    constexpr float MaxWaterDepth = 1.0f;

    constexpr uint32_t ScanTime = 4000;         // ms between two looks for a node, and up to half as much more
    constexpr uint32_t WalkTime = 30000;        // ms a bot has to get to a node or a corpse
    constexpr uint32_t TaskTime = 15000;        // ms its map has to run a task
    constexpr uint32_t CastTime = 20000;        // ms a cast on a node or a corpse may take
    constexpr uint32_t SkinTime = 30000;        // ms a skinner waits for a corpse to be looted

    constexpr uint16_t SecondarySkills[] = { SKILL_FIRST_AID, SKILL_COOKING, SKILL_FISHING };

    constexpr uint32_t CraftTime = 120000;      // ms a bot crafts in one visit at most
    // yards around the bot in which it looks for an anvil or a forge
    constexpr float FocusRange = 150.0f;
    // the bot stands this close to one before it uses it
    constexpr float FocusReach = 4.0f;
    // a fire the bot has lit itself is used for this long and this near to it
    constexpr uint32_t FireTime = 60000;
    constexpr float FireReach = 5.0f;

    // tools of one profession that a bot carries at most: they take room in its backpack,
    // and a backpack that is nearly full sends the bot to a town
    constexpr size_t MaxTools = 3;

    /// a time of Util::getMSTime() is reached, also when the counter wrapped around
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    float distance2d(LocationVector const& left, LocationVector const& right)
    {
        const float dx = left.x - right.x;
        const float dy = left.y - right.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    bool isPrimaryProfession(uint32_t skill)
    {
        if (skill == 0)
            return false;

        const auto* const skillLine = sSkillLineStore.lookupEntry(skill);
        return skillLine != nullptr && skillLine->type == SKILL_TYPE_PROFESSION;
    }

    bool isSecondaryProfession(uint32_t skill)
    {
        return skill == SKILL_COOKING || skill == SKILL_FIRST_AID || skill == SKILL_FISHING;
    }

    /// one the bots learn
    bool isTaughtProfession(uint32_t skill)
    {
        return isPrimaryProfession(skill) || isSecondaryProfession(skill);
    }

    /// the spell focus that a spell puts on the ground (a cooking fire), 0: none
    uint32_t litFocus(SpellInfo const& spell)
    {
        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (spell.getEffect(i) != SPELL_EFFECT_SUMMON_OBJECT)
                continue;

            GameObjectProperties const* properties = sMySQLStore.getGameObjectProperties(static_cast<uint32_t>(spell.getEffectMiscValue(i)));
            if (properties != nullptr && properties->type == GAMEOBJECT_TYPE_SPELL_FOCUS)
                return properties->spell_focus.focus_id;
        }

        return 0;
    }

    /// the lock type of the nodes of a gathering skill, 0: the skill has no nodes
    uint32_t nodeLockType(uint16_t skill)
    {
        switch (skill)
        {
            case SKILL_HERBALISM:
                return LOCKTYPE_HERBALISM;
            case SKILL_MINING:
                return LOCKTYPE_MINING;
            default:
                return 0;
        }
    }

    /// the spell is what a gatherer of that skill casts on a node or on a corpse
    bool isGatherSpell(SpellInfo const& spell, uint16_t skill)
    {
        const uint32_t lockType = nodeLockType(skill);

        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (skill == SKILL_SKINNING && spell.getEffect(i) == SPELL_EFFECT_SKINNING)
                return true;

            if (lockType != 0 && spell.getEffect(i) == SPELL_EFFECT_OPEN_LOCK && static_cast<uint32_t>(spell.getEffectMiscValue(i)) == lockType)
                return true;
        }

        return false;
    }

    /// The skill value a character of that level would have. A gatherer keeps up with the
    /// land it hunts in, a crafter is a few points behind.
    uint32_t wantedSkillValue(uint32_t level, uint32_t guidLow, bool gathering)
    {
        uint32_t value = level * 5;
        // the last ten levels of 3.x bring 100 points
        if (level > 70)
            value += (level - 70) * 5;

        if (!gathering)
            value -= std::min(value, guidLow % 16);

        return std::max<uint32_t>(value, 1);
    }

    /// on the way to a place in front of the target. False: there is no way to it
    bool walkTo(Player& bot, BotState& state, LocationVector const& target, float stopBefore)
    {
        const LocationVector own = bot.GetPosition();
        const float distance = distance2d(own, target);
        if (distance < 0.1f)
            return true;

        // on the side the bot comes from
        const float keep = std::min(stopBefore, distance);
        const float x = target.x + (own.x - target.x) / distance * keep;
        const float y = target.y + (own.y - target.y) / distance * keep;
        return sBotWalk.approach(bot, state.shortWalk, BotWalk::keyOf(target), LocationVector(x, y, target.z, 0.0f), MoveIdProfession, bot.movespline->Finalized()) != WalkStep::Blocked;
    }
}

BotProfession& BotProfession::getInstance()
{
    static BotProfession mInstance;
    return mInstance;
}

//////////////////////////////////////////////////////////////////////////////////////////
// World thread, once: what the trainers teach and where it can be used

void BotProfession::build()
{
    if (m_built.load())
        return;

    // every set of spells a trainer of this build teaches
    std::set<uint32_t> spellSets;
    for (const auto& [entry, properties] : *sMySQLStore.getCreaturePropertiesStore())
    {
        Trainer const* trainer = sObjectMgr.getTrainer(entry);
        if (trainer != nullptr && trainer->spellset_id != 0)
            spellSets.insert(trainer->spellset_id);
    }

    std::set<uint32_t> seenRecipes;
    for (const uint32_t spellSetId : spellSets)
    {
        const auto* spells = sObjectMgr.getTrainerSpellSetById(spellSetId);
        if (spells == nullptr)
            continue;

        for (const TrainerSpell& trainerSpell : *spells)
        {
            SpellInfo const* taught = trainerSpell.castRealSpell != nullptr ? trainerSpell.castRealSpell : trainerSpell.learnSpell;
            if (taught == nullptr)
                continue;

            // a rank of a profession: the spell of the trainer gives the skill a step
            uint32_t rankSkill = 0;
            int32_t rankStep = 0;
            const auto readStep = [&rankSkill, &rankStep](SpellInfo const* spell, uint32_t effect)
            {
                if (spell == nullptr || rankSkill != 0)
                    return;

                for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
                {
                    if (spell->getEffect(i) != effect)
                        continue;

                    const auto skill = static_cast<uint32_t>(spell->getEffectMiscValue(i));
                    if (!isTaughtProfession(skill))
                        continue;

                    rankSkill = skill;
                    rankStep = spell->calculateEffectValue(i);
                    return;
                }
            };

            readStep(trainerSpell.castSpell, SPELL_EFFECT_SKILL_STEP);
            if (rankSkill == 0 && trainerSpell.castSpell != nullptr)
            {
                for (const auto& [skillLine, step] : sSpellMgr.getExtraSkillSteps(trainerSpell.castSpell->getId()))
                {
                    if (!isTaughtProfession(skillLine))
                        continue;

                    rankSkill = skillLine;
                    rankStep = step;
                    break;
                }
            }
            readStep(taught, SPELL_EFFECT_SKILL);

            if (rankSkill != 0)
            {
                if (rankStep < 1 || rankStep > 20)
                    continue;

                Rank rank;
                rank.step = static_cast<uint16_t>(rankStep);
                rank.requiredLevel = trainerSpell.requiredLevel;
                rank.requiredSkill = trainerSpell.requiredSkillLine == rankSkill ? trainerSpell.requiredSkillLineValue : 0;
                rank.castSpell = trainerSpell.castSpell != nullptr ? trainerSpell.castSpell->getId() : 0;
                rank.learnSpell = trainerSpell.learnSpell != nullptr ? trainerSpell.learnSpell->getId() : 0;

                Profession& profession = m_professions[static_cast<uint16_t>(rankSkill)];

                // the same rank from another trainer: the one that asks for less
                const auto known = std::find_if(profession.ranks.begin(), profession.ranks.end(), [&rank](Rank const& other) { return other.step == rank.step; });
                if (known == profession.ranks.end())
                    profession.ranks.push_back(rank);
                else if (std::tie(rank.requiredLevel, rank.requiredSkill) < std::tie(known->requiredLevel, known->requiredSkill))
                    *known = rank;

                // herbalism, mining and skinning: the rank itself is what is cast on a node
                if (isGatherSpell(*taught, static_cast<uint16_t>(rankSkill)))
                    profession.gatherSpells.push_back(taught);

                continue;
            }

            // a recipe: reagents in, an item out
            uint32_t item = 0;
            for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
            {
                if (taught->getEffect(i) == SPELL_EFFECT_CREATE_ITEM && taught->getEffectItemType(i) != 0)
                {
                    item = taught->getEffectItemType(i);
                    break;
                }
            }

            if (item == 0 || sMySQLStore.getItemProperties(item) == nullptr)
                continue;

            bool hasReagents = false;
            for (uint8_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
            {
                if (taught->getReagent(i) > 0 && taught->getReagentCount(i) != 0)
                    hasReagents = true;
            }

            if (!hasReagents)
                continue;

            const auto* const skillEntry = sSpellMgr.getFirstSkillEntryForSpell(taught->getId());
            uint32_t recipeSkill = trainerSpell.requiredSkillLine;
            if (!isTaughtProfession(recipeSkill))
                recipeSkill = skillEntry != nullptr ? skillEntry->skilline : 0;

            if (!isTaughtProfession(recipeSkill) || !seenRecipes.insert(taught->getId()).second)
                continue;

            Recipe recipe;
            recipe.spell = taught;
            recipe.requiredSkill = trainerSpell.requiredSkillLine == recipeSkill ? trainerSpell.requiredSkillLineValue : 0;
            recipe.requiredLevel = trainerSpell.requiredLevel;
            recipe.grey = skillEntry != nullptr && skillEntry->skilline == recipeSkill ? skillEntry->grey : 0;
            recipe.item = item;
            recipe.focus = taught->getRequiresSpellFocus();

            for (uint8_t i = 0; i < MAX_SPELL_TOTEMS; ++i)
            {
                if (taught->getTotem(i) != 0)
                    recipe.needsTools = true;
            }

            for (uint8_t i = 0; i < MAX_SPELL_TOTEM_CATEGORIES; ++i)
            {
                if (taught->getTotemCategory(i) != 0)
                    recipe.needsTools = true;
            }

            m_professions[static_cast<uint16_t>(recipeSkill)].recipes.push_back(recipe);
        }
    }

    // what a gatherer casts when its rank does not do it itself: a spell that comes with the skill
    for (auto& [skill, profession] : m_professions)
    {
        if (nodeLockType(skill) == 0 && skill != SKILL_SKINNING)
            continue;

        for (const auto& [_, skillEntry] : sSpellMgr.getSkillEntryRangeForSkill(skill))
        {
            SpellInfo const* spell = skillEntry != nullptr ? sSpellMgr.getSpellInfo(skillEntry->spell) : nullptr;
            if (spell != nullptr && isGatherSpell(*spell, skill))
                profession.gatherSpells.push_back(spell);
        }

        auto& spells = profession.gatherSpells;
        std::sort(spells.begin(), spells.end(), [](SpellInfo const* left, SpellInfo const* right) { return left->getId() > right->getId(); });
        spells.erase(std::unique(spells.begin(), spells.end()), spells.end());
    }

    // a cook lights its own fire
    for (const auto& [_, skillEntry] : sSpellMgr.getSkillEntryRangeForSkill(SKILL_COOKING))
    {
        SpellInfo const* spell = skillEntry != nullptr ? sSpellMgr.getSpellInfo(skillEntry->spell) : nullptr;
        if (spell == nullptr || litFocus(*spell) == 0)
            continue;

        if (m_fireSpell == nullptr || spell->getId() < m_fireSpell->getId())
            m_fireSpell = spell;
    }

    // The tools. A spell names the item itself or a kind of tool; for a kind the plainest
    // item of it is taken. Only what a vendor would have: an item of normal quality.
    struct ToolItem
    {
        uint32_t entry;
        uint32_t categoryType;
        uint32_t categoryMask;
        uint32_t requiredLevel;
        uint32_t itemLevel;
    };
    std::vector<ToolItem> toolItems;

    const bool hasToolKinds = WoW::isServerExpansionAtLeast(WoW::Expansion::_TBC);
    if (hasToolKinds)
    {
        for (const auto& [entry, properties] : *sMySQLStore.getItemPropertiesStore())
        {
            if (properties.TotemCategory == 0 || properties.Quality > ITEM_QUALITY_NORMAL)
                continue;

            const auto* const category = sTotemCategoryStore.lookupEntry(properties.TotemCategory);
            if (category != nullptr)
                toolItems.push_back({ entry, category->categoryType, category->categoryMask, properties.RequiredLevel, properties.ItemLevel });
        }
    }

    std::unordered_map<uint32_t, uint32_t> toolOfKind;
    const auto toolForKind = [&toolItems, &toolOfKind](uint32_t totemCategory) -> uint32_t
    {
        if (const auto itr = toolOfKind.find(totemCategory); itr != toolOfKind.end())
            return itr->second;

        ToolItem const* best = nullptr;
        if (const auto* const wanted = sTotemCategoryStore.lookupEntry(totemCategory))
        {
            for (ToolItem const& tool : toolItems)
            {
                if (tool.categoryType != wanted->categoryType || (tool.categoryMask & wanted->categoryMask) == 0)
                    continue;

                if (best == nullptr || std::tie(tool.requiredLevel, tool.itemLevel, tool.entry) < std::tie(best->requiredLevel, best->itemLevel, best->entry))
                    best = &tool;
            }
        }

        const uint32_t entry = best != nullptr ? best->entry : 0;
        toolOfKind[totemCategory] = entry;
        return entry;
    };

    const auto addTools = [&toolForKind, hasToolKinds](Profession& profession, SpellInfo const& spell, uint32_t fromSkill)
    {
        const auto add = [&profession, fromSkill](uint32_t item)
        {
            ItemProperties const* properties = item != 0 ? sMySQLStore.getItemProperties(item) : nullptr;
            if (properties == nullptr || properties->Quality > ITEM_QUALITY_NORMAL)
                return;

            for (Tool& tool : profession.tools)
            {
                if (tool.item == item)
                {
                    tool.fromSkill = std::min(tool.fromSkill, fromSkill);
                    return;
                }
            }

            profession.tools.push_back({ item, fromSkill });
        };

        for (uint8_t i = 0; i < MAX_SPELL_TOTEMS; ++i)
            add(spell.getTotem(i));

        if (!hasToolKinds)
            return;

        for (uint8_t i = 0; i < MAX_SPELL_TOTEM_CATEGORIES; ++i)
        {
            if (spell.getTotemCategory(i) != 0)
                add(toolForKind(spell.getTotemCategory(i)));
        }
    };

    std::set<uint32_t> focuses;
    size_t recipeCount = 0;

    for (auto& [skill, profession] : m_professions)
    {
        std::sort(profession.ranks.begin(), profession.ranks.end(), [](Rank const& left, Rank const& right) { return left.step < right.step; });
        std::sort(profession.recipes.begin(), profession.recipes.end(), [](Recipe const& left, Recipe const& right)
        {
            if (left.requiredSkill != right.requiredSkill)
                return left.requiredSkill > right.requiredSkill;

            return left.spell->getId() > right.spell->getId();
        });

        for (SpellInfo const* spell : profession.gatherSpells)
            addTools(profession, *spell, 0);

        if (skill == SKILL_COOKING && m_fireSpell != nullptr)
            addTools(profession, *m_fireSpell, 0);

        for (Recipe const& recipe : profession.recipes)
        {
            addTools(profession, *recipe.spell, recipe.requiredSkill);
            if (recipe.focus != 0)
                focuses.insert(recipe.focus);
        }

        std::sort(profession.tools.begin(), profession.tools.end(), [](Tool const& left, Tool const& right) { return std::tie(left.fromSkill, left.item) < std::tie(right.fromSkill, right.item); });
        if (profession.tools.size() > MaxTools)
            profession.tools.resize(MaxTools);

        for (Tool const& tool : profession.tools)
            m_toolItems.insert(tool.item);

        recipeCount += profession.recipes.size();
    }

    // the plainest fishing pole: what the vendor of fishing supplies has
    if (const auto fishing = m_professions.find(SKILL_FISHING); fishing != m_professions.end())
    {
        ItemProperties const* pole = nullptr;
        for (const auto& [entry, properties] : *sMySQLStore.getItemPropertiesStore())
        {
            if (properties.Class != ITEM_CLASS_WEAPON || properties.SubClass != ITEM_SUBCLASS_WEAPON_FISHING_POLE || properties.Quality != ITEM_QUALITY_NORMAL
                || properties.RequiredLevel > 1 || properties.RequiredSkillRank > 1 || properties.BuyPrice == 0)
            {
                continue;
            }

            if (pole == nullptr || std::tie(properties.ItemLevel, properties.ItemId) < std::tie(pole->ItemLevel, pole->ItemId))
                pole = &properties;
        }

        if (pole != nullptr)
        {
            fishing->second.tools.push_back({ pole->ItemId, 0 });
            m_toolItems.insert(pole->ItemId);
        }
    }

    // the nodes: chests with a lock that herbalism or mining opens
    for (const auto& [entry, properties] : *sMySQLStore.getGameObjectPropertiesStore())
    {
        if (properties.type != GAMEOBJECT_TYPE_CHEST || properties.chest.lock_id == 0 || properties.chest.loot_id == 0 || properties.chest.quest_id != 0)
            continue;

        const auto* const lock = sLockStore.lookupEntry(properties.chest.lock_id);
        if (lock == nullptr)
            continue;

        for (uint8_t i = 0; i < LOCK_NUM_CASES; ++i)
        {
            if (lock->locktype[i] != LOCK_KEY_SKILL)
                continue;

            uint16_t skill = 0;
            if (lock->lockmisc[i] == LOCKTYPE_HERBALISM)
                skill = SKILL_HERBALISM;
            else if (lock->lockmisc[i] == LOCKTYPE_MINING)
                skill = SKILL_MINING;
            else
                continue;

            m_nodes[entry] = { skill, lock->minlockskill[i] };
            break;
        }
    }

    // the anvils, forges and the like that a recipe asks for
    size_t focusCount = 0;
    if (!focuses.empty())
    {
        for (uint32_t mapId = 0; mapId < sMySQLStore._gameobjectSpawnsStore.size(); ++mapId)
        {
            if (sMySQLStore._gameobjectSpawnsStore[mapId].empty() || sMapMgr.findBaseMap(mapId) == nullptr)
                continue;

            for (const auto* spawn : sMySQLStore._gameobjectSpawnsStore[mapId])
            {
                if (spawn == nullptr || (spawn->phase & 1) == 0)
                    continue;

                GameObjectProperties const* properties = sMySQLStore.getGameObjectProperties(spawn->entry);
                if (properties == nullptr || properties->type != GAMEOBJECT_TYPE_SPELL_FOCUS || !focuses.contains(properties->spell_focus.focus_id))
                    continue;

                m_focusSpots[properties->spell_focus.focus_id].push_back({ mapId, spawn->spawnPoint });
                ++focusCount;
            }
        }
    }

    if (worldConfig.bots.professionHuntReagents)
        findReagentDrops();

    sLogger.info("TestBots : professions: {} skills with a trainer, {} recipes, {} kinds of nodes, {} anvils and forges",
        m_professions.size(), recipeCount, m_nodes.size(), focusCount);

    m_built = true;
}

// Which creatures often drop what a recipe needs: cloth, leather scraps, essences.
void BotProfession::findReagentDrops()
{
    std::unordered_set<uint32_t> reagents;
    for (const auto& [skill, profession] : m_professions)
    {
        for (Recipe const& recipe : profession.recipes)
        {
            for (uint8_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
            {
                if (recipe.spell->getReagent(i) > 0)
                    reagents.insert(static_cast<uint32_t>(recipe.spell->getReagent(i)));
            }
        }
    }

    // a group is shared by many creatures: it is read once. The chances are in percent.
    using Drops = std::vector<std::pair<uint32_t, float>>;
    std::unordered_map<uint32_t, Drops> groups;

    const auto collect = [&reagents, &groups](auto const& self, LootRowSet const& rows, Drops& found, uint8_t depth) -> void
    {
        const auto add = [&](LootEntry const& entry, float chance)
        {
            if (entry.groupId == 0)
            {
                if (!entry.item.isCurrency && reagents.contains(entry.item.itemId))
                    found.emplace_back(entry.item.itemId, chance);
                return;
            }

            if (depth >= 4)
                return;

            auto itr = groups.find(entry.groupId);
            if (itr == groups.end())
            {
                Drops inside;
                if (LootRowSet const* group = sLootMgr.getLootGroup(entry.groupId))
                    self(self, *group, inside, static_cast<uint8_t>(depth + 1));

                itr = groups.emplace(entry.groupId, std::move(inside)).first;
            }

            for (const auto& [item, itemChance] : itr->second)
                found.emplace_back(item, itemChance * chance / 100.0f);
        };

        for (LootEntry const& entry : rows.getIndependent())
            add(entry, std::min(entry.item.chance, 100.0f));

        // one row of these drops: what is without a chance shares what the others leave
        for (const auto& [index, entries] : rows.getExclusive())
        {
            float left = 100.0f;
            uint32_t sharing = 0;
            for (LootEntry const& entry : entries)
            {
                left -= std::max(entry.item.chance, 0.0f);
                sharing += entry.item.chance <= 0.0f ? 1 : 0;
            }

            for (LootEntry const& entry : entries)
                add(entry, entry.item.chance > 0.0f ? std::min(entry.item.chance, 100.0f) : std::max(left, 0.0f) / static_cast<float>(sharing));
        }
    };

    Drops found;
    for (const auto& [creatureEntry, loot] : sLootMgr.getCreatureLoot())
    {
        LootRowSet const* rows = loot != nullptr ? loot->getRowSet(0) : nullptr;
        if (rows == nullptr)
            continue;

        found.clear();
        collect(collect, *rows, found, 0);

        std::vector<uint32_t> often;
        for (const auto& [item, chance] : found)
        {
            if (chance >= ReagentDropPercent)
                often.push_back(item);
        }

        if (often.empty())
            continue;

        std::sort(often.begin(), often.end());
        often.erase(std::unique(often.begin(), often.end()), often.end());
        m_reagentDrops.emplace(creatureEntry, std::move(often));
    }
}

void BotProfession::updateMissing(Player& bot, BotState& state) const
{
    ProfessionState& profession = state.profession;
    const uint32_t now = Util::getMSTime();
    if (!m_built.load() || m_reagentDrops.empty() || (profession.missingAt != 0 && !isReached(now, profession.missingAt)))
        return;

    profession.missingAt = std::max<uint32_t>(now + MissingTime, 1);
    profession.missing.clear();
    if (profession.craftSkill == 0 && !profession.hasSecondary)
        return;

    for (const uint16_t skill : { profession.craftSkill, static_cast<uint16_t>(SKILL_FIRST_AID), static_cast<uint16_t>(SKILL_COOKING) })
    {
        if (isSecondaryProfession(skill) && (!profession.hasSecondary || !bot.hasSkillLine(skill)))
            continue;

        Profession const* known = professionOf(skill);
        if (known == nullptr)
            continue;

        // (the recipes with the highest skill come first: the few it makes next)
        const uint32_t value = bot.getSkillLineCurrent(skill, false);
        uint32_t looked = 0;
        for (Recipe const& recipe : known->recipes)
        {
            if (recipe.requiredSkill > value || value >= recipe.grey || !bot.hasSpell(recipe.spell->getId()))
                continue;

            for (uint8_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
            {
                if (recipe.spell->getReagent(i) <= 0)
                    continue;

                // enough for a visit to a town
                const auto item = static_cast<uint32_t>(recipe.spell->getReagent(i));
                if (bot.getItemInterface()->GetItemCount(item, true) < recipe.spell->getReagentCount(i) * std::max(1u, worldConfig.bots.professionCraftsPerVisit))
                    profession.missing.push_back(item);
            }

            if (++looked >= RecipesAhead)
                break;
        }
    }

    std::sort(profession.missing.begin(), profession.missing.end());
    profession.missing.erase(std::unique(profession.missing.begin(), profession.missing.end()), profession.missing.end());
}

bool BotProfession::dropsMissing(ProfessionState const& profession, uint32_t creatureEntry) const
{
    if (profession.missing.empty())
        return false;

    const auto itr = m_reagentDrops.find(creatureEntry);
    if (itr == m_reagentDrops.end())
        return false;

    return std::any_of(itr->second.begin(), itr->second.end(), [&profession](uint32_t item)
    {
        return std::binary_search(profession.missing.begin(), profession.missing.end(), item);
    });
}

void BotProfession::shutdown()
{
    m_stopped = true;
}

ProfessionTotals BotProfession::getTotals() const
{
    ProfessionTotals totals;
    totals.gathered = m_gathered.load();
    totals.skinned = m_skinned.load();
    totals.crafted = m_crafted.load();
    return totals;
}

BotProfession::Profession const* BotProfession::professionOf(uint16_t skill) const
{
    if (skill == 0)
        return nullptr;

    const auto itr = m_professions.find(skill);
    return itr != m_professions.end() ? &itr->second : nullptr;
}

StockList BotProfession::wantedMaterials(Player const& bot, BotState const& state) const
{
    StockList stock;
    ProfessionState const& profession = state.profession;
    if (!m_built.load() || !worldConfig.bots.professionKeepMaterials || (profession.craftSkill == 0 && !profession.hasSecondary))
        return stock;

    for (const uint16_t skill : { profession.craftSkill, static_cast<uint16_t>(SKILL_FIRST_AID), static_cast<uint16_t>(SKILL_COOKING) })
    {
        Profession const* known = skill != 0 && bot.hasSkillLine(skill) ? professionOf(skill) : nullptr;
        if (known == nullptr)
            continue;

        // (the ones with the highest skill first, as in updateMissing())
        const uint32_t value = bot.getSkillLineCurrent(skill, false);
        uint32_t looked = 0;
        for (Recipe const& recipe : known->recipes)
        {
            if (recipe.requiredSkill > value || value >= recipe.grey || !bot.hasSpell(recipe.spell->getId()))
                continue;

            for (uint8_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
            {
                if (recipe.spell->getReagent(i) > 0)
                    stock.want(static_cast<uint32_t>(recipe.spell->getReagent(i)), recipe.spell->getReagentCount(i) * std::max(1u, worldConfig.bots.professionCraftsPerVisit));
            }

            if (++looked >= RecipesAhead)
                break;
        }
    }

    return stock;
}

bool BotProfession::isKeptTool(BotState const& state, uint32_t itemEntry) const
{
    if (state.profession.gatherSkill == 0 && state.profession.craftSkill == 0 && !state.profession.hasSecondary)
        return false;

    return m_built.load() && m_toolItems.contains(itemEntry);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread, in the update of the bot: its professions

void BotProfession::choose(Player const& bot, uint16_t& gatherSkill, uint16_t& craftSkill) const
{
    struct Pair
    {
        uint16_t gather;
        uint16_t craft;
    };

    // what goes together, by the armor of the class: ore for who wears plate and mail,
    // hides for leather and mail, herbs for the casters
    static constexpr Pair Plate[] = { { SKILL_MINING, SKILL_BLACKSMITHING }, { SKILL_MINING, SKILL_ENGINEERING }, { SKILL_MINING, SKILL_JEWELCRAFTING } };
    static constexpr Pair Mail[] = { { SKILL_SKINNING, SKILL_LEATHERWORKING }, { SKILL_MINING, SKILL_ENGINEERING }, { SKILL_SKINNING, SKILL_LEATHERWORKING }, { SKILL_MINING, SKILL_JEWELCRAFTING } };
    static constexpr Pair Leather[] = { { SKILL_SKINNING, SKILL_LEATHERWORKING }, { SKILL_HERBALISM, SKILL_ALCHEMY }, { SKILL_SKINNING, SKILL_LEATHERWORKING } };
    static constexpr Pair Cloth[] = { { SKILL_HERBALISM, SKILL_ALCHEMY }, { SKILL_HERBALISM, SKILL_INSCRIPTION }, { SKILL_HERBALISM, SKILL_ALCHEMY }, { SKILL_HERBALISM, SKILL_TAILORING } };

    Pair const* pairs = Leather;
    uint32_t pairCount = static_cast<uint32_t>(std::size(Leather));

    switch (bot.getClass())
    {
        case WARRIOR:
        case PALADIN:
        case DEATHKNIGHT:
            pairs = Plate;
            pairCount = static_cast<uint32_t>(std::size(Plate));
            break;

        case HUNTER:
        case SHAMAN:
            pairs = Mail;
            pairCount = static_cast<uint32_t>(std::size(Mail));
            break;

        case MAGE:
        case PRIEST:
        case WARLOCK:
            pairs = Cloth;
            pairCount = static_cast<uint32_t>(std::size(Cloth));
            break;

        default:
            break;
    }

    // the same answer for a bot on every run
    uint32_t hash = bot.getGuidLow() * 2654435761u;
    hash ^= hash >> 15;

    const uint32_t gatherRoll = hash % 100;
    const uint32_t craftRoll = (hash / 100) % 100;
    Pair pair = pairs[(hash / 10000) % pairCount];

    // a profession this build has no trainer for: the first pair of the class
    const auto canBeLearned = [this](uint16_t skill)
    {
        Profession const* profession = professionOf(skill);
        return profession != nullptr && !profession->ranks.empty();
    };

    if (!canBeLearned(pair.gather) || !canBeLearned(pair.craft))
        pair = pairs[0];

    const auto& settings = worldConfig.bots;

    gatherSkill = gatherRoll < settings.professionGatherPercent && canBeLearned(pair.gather) ? pair.gather : 0;
    craftSkill = craftRoll < settings.professionCraftPercent && canBeLearned(pair.craft) ? pair.craft : 0;

    if (gatherSkill == SKILL_SKINNING && !settings.professionSkinning)
        gatherSkill = 0;
}

void BotProfession::prepare(Player& bot, BotState& state) const
{
    ProfessionState& profession = state.profession;
    profession = ProfessionState{};
    profession.checked = true;

    if (!worldConfig.bots.professionsEnabled || !m_built.load() || m_stopped.load())
        return;

    uint16_t gatherSkill = 0;
    uint16_t craftSkill = 0;
    choose(bot, gatherSkill, craftSkill);

    // what it has learned from trainers, see BotTraining.hpp
    if (worldConfig.bots.earnedProgress)
    {
        profession.gatherSkill = gatherSkill != 0 && bot.hasSkillLine(gatherSkill) ? gatherSkill : 0;
        profession.gatherSpell = profession.gatherSkill != 0 ? gatherSpellOf(bot, gatherSkill) : nullptr;
        profession.craftSkill = craftSkill != 0 && bot.hasSkillLine(craftSkill) ? craftSkill : 0;
        profession.hasSecondary = std::any_of(std::begin(SecondarySkills), std::end(SecondarySkills), [&bot](uint16_t skill) { return bot.hasSkillLine(skill); });
        profession.scanAt = Util::getMSTime() + Util::getRandomUInt(ScanTime);
        return;
    }

    const uint32_t level = bot.getLevel();

    if (gatherSkill != 0 && learn(bot, gatherSkill, wantedSkillValue(level, bot.getGuidLow(), true)))
    {
        profession.gatherSkill = gatherSkill;
        profession.gatherSpell = gatherSpellOf(bot, gatherSkill);
    }

    if (craftSkill != 0 && learn(bot, craftSkill, wantedSkillValue(level, bot.getGuidLow(), false)))
        profession.craftSkill = craftSkill;

    // what everybody may learn besides: cooking, first aid and fishing
    if (hasSecondarySkills(bot))
    {
        for (const uint16_t skill : SecondarySkills)
        {
            if (skill == SKILL_FISHING && !worldConfig.bots.fishingEnabled)
                continue;

            if (learn(bot, skill, wantedSkillValue(level, bot.getGuidLow(), false)))
                profession.hasSecondary = true;
        }
    }

    // not all bots look for nodes in the same update
    profession.scanAt = Util::getMSTime() + Util::getRandomUInt(ScanTime);
}

bool BotProfession::hasSecondarySkills(Player const& bot) const
{
    uint32_t hash = (bot.getGuidLow() + 1) * 2246822519u;
    hash ^= hash >> 13;
    return hash % 100 < worldConfig.bots.professionSecondaryPercent;
}

std::array<uint16_t, 5> BotProfession::wantedSkills(Player const& bot) const
{
    std::array<uint16_t, 5> skills{};
    static_assert(std::size(SecondarySkills) + 2 <= skills.size());
    if (!worldConfig.bots.professionsEnabled || !m_built.load() || m_stopped.load())
        return skills;

    choose(bot, skills[0], skills[1]);

    size_t count = 2;
    for (const uint16_t skill : SecondarySkills)
    {
        if (hasSecondarySkills(bot) && (skill != SKILL_FISHING || worldConfig.bots.fishingEnabled))
            skills[count++] = skill;
    }

    return skills;
}

bool BotProfession::learn(Player& bot, uint16_t skill, uint32_t wantedValue) const
{
    // a new profession needs a free place for it
    if (isPrimaryProfession(skill) && !bot.hasSkillLine(skill) && bot.getFreePrimaryProfessionPoints() == 0)
        return false;

    train(bot, skill, wantedValue);
    return bot.hasSkillLine(skill);
}

void BotProfession::train(Player& bot, uint16_t skill, uint32_t wantedValue) const
{
    Profession const* profession = professionOf(skill);
    if (profession == nullptr)
        return;

    const uint32_t level = bot.getLevel();

    // the ranks, one after the other, as far as the trainer gives them at this level and skill
    // (who has to earn everything buys them and the recipes, see BotTraining.hpp)
    const bool isEarned = worldConfig.bots.earnedProgress;
    for (Rank const& rank : profession->ranks)
    {
        if (isEarned)
            break;

        const auto rankMaximum = static_cast<uint16_t>(rank.step * 75);
        const bool hasSkill = bot.hasSkillLine(skill);
        if (hasSkill && bot.getSkillLineMax(skill) >= rankMaximum)
            continue;

        if (rank.requiredLevel > level)
            break;

        // what the bot has, or would have worked its way up to with the rank before
        uint32_t current = 0;
        uint32_t reachable = 0;
        if (hasSkill)
        {
            current = bot.getSkillLineCurrent(skill, false);
            reachable = std::max<uint32_t>(current, std::min<uint32_t>(wantedValue, bot.getSkillLineMax(skill)));
        }

        if (rank.requiredSkill > reachable)
            break;

        if (reachable > current)
            bot.advanceSkillLine(skill, static_cast<uint16_t>(reachable - current));

        // what the trainer does when the rank is bought
        if (rank.castSpell != 0)
        {
            bot.castSpell(&bot, rank.castSpell, true);

            for (const auto& [skillLine, step] : sSpellMgr.getExtraSkillSteps(rank.castSpell))
                bot.applySkillStep(skillLine, step);
        }
        else if (rank.learnSpell != 0)
        {
            bot.addSpell(rank.learnSpell);
        }

        // the step of the rank, should the spell of the trainer not have given it by now
        if (!bot.hasSkillLine(skill) || bot.getSkillLineMax(skill) < rankMaximum)
            bot.applySkillStep(skill, rank.step);

        if (!bot.hasSkillLine(skill))
            return;
    }

    if (!bot.hasSkillLine(skill))
        return;

    const uint32_t maximum = bot.getSkillLineMax(skill);
    uint32_t value = bot.getSkillLineCurrent(skill, false);
    if (std::min(wantedValue, maximum) > value)
    {
        bot.advanceSkillLine(skill, static_cast<uint16_t>(std::min(wantedValue, maximum) - value));
        value = bot.getSkillLineCurrent(skill, false);
    }

    // the recipes of the trainers up to that value
    for (Recipe const& recipe : profession->recipes)
    {
        if (isEarned || recipe.requiredSkill > value || recipe.requiredLevel > level)
            continue;

        if (!bot.hasSpell(recipe.spell->getId()))
            bot.addSpell(recipe.spell->getId());
    }

    if (!isEarned && skill == SKILL_COOKING && m_fireSpell != nullptr && !bot.hasSpell(m_fireSpell->getId()))
        bot.addSpell(m_fireSpell->getId());

    // the tools its spells ask for
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return;

    for (Tool const& tool : profession->tools)
    {
        if (tool.fromSkill > value)
            break;

        if (bot.hasItem(tool.item))
            continue;

        ItemProperties const* properties = sMySQLStore.getItemProperties(tool.item);
        const uint64_t price = isEarned && properties != nullptr ? properties->BuyPrice : 0;
        if (bot.hasEnoughCoinage(price) && items->AddItemById(tool.item, 1, 0))
            bot.modCoinage(-static_cast<int64_t>(price));
    }

    // on a 1.x server a fire needs wood: bought here, enough for one
    if (skill == SKILL_COOKING && m_fireSpell != nullptr)
    {
        for (uint8_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
        {
            if (m_fireSpell->getReagent(i) <= 0 || m_fireSpell->getReagentCount(i) == 0)
                continue;

            const auto entry = static_cast<uint32_t>(m_fireSpell->getReagent(i));
            const uint32_t count = m_fireSpell->getReagentCount(i);
            ItemProperties const* wood = sMySQLStore.getItemProperties(entry);
            if (wood == nullptr || items->GetItemCount(entry) >= count || !bot.hasEnoughCoinage(static_cast<uint64_t>(wood->BuyPrice) * count))
                continue;

            if (items->AddItemById(entry, count, 0))
                bot.modCoinage(-static_cast<int64_t>(static_cast<uint64_t>(wood->BuyPrice) * count));
        }
    }
}

SpellInfo const* BotProfession::gatherSpellOf(Player const& bot, uint16_t skill) const
{
    Profession const* profession = professionOf(skill);
    if (profession == nullptr)
        return nullptr;

    for (SpellInfo const* spell : profession->gatherSpells)
    {
        if (bot.hasSpell(spell->getId()))
            return spell;
    }

    return nullptr;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread, in the update of the bot: nodes and corpses

void BotProfession::onKill(Player& bot, BotState& state, Creature& creature) const
{
    ProfessionState& profession = state.profession;
    if (profession.gatherSkill != SKILL_SKINNING || profession.gatherSpell == nullptr || !worldConfig.bots.professionSkinning)
        return;

    if (!sLootMgr.isSkinnable(creature.getEntry()) || creature.GetRequiredLootSkill() != SKILL_SKINNING)
        return;

    // the rule of the skinning spell: five points for a level, a beginner gets a hundred on top
    const uint32_t skill = bot.getSkillLineCurrent(SKILL_SKINNING);
    const uint32_t level = creature.getLevel();
    if (skill >= 100 ? skill < level * 5 : skill + 100 < level * 10)
        return;

    profession.skinGuid = creature.getGuid();
    profession.skinUntil = Util::getMSTime() + SkinTime;
}

void BotProfession::resetGather(ProfessionState& profession, bool skipTarget) const
{
    // a node that could not be used is not walked to again and again
    if (skipTarget && !profession.targetIsCorpse && profession.targetGuid != 0)
    {
        profession.skipped[profession.skipCursor % std::size(profession.skipped)] = profession.targetGuid;
        ++profession.skipCursor;
    }

    profession.stage = GatherStage::None;
    profession.openUntil = 0;
    profession.targetGuid = 0;
    profession.targetIsCorpse = false;
    profession.walking = false;
}

bool BotProfession::gatherStep(Player& bot, BotState& state)
{
    ProfessionState& profession = state.profession;
    if (profession.gatherSkill == 0 || profession.gatherSpell == nullptr)
        return false;

    if (!worldConfig.bots.professionsEnabled || m_stopped.load())
        return false;

    // only where it hunts: not on a journey, not in a town, not in a dungeon
    if ((state.plan.role != Role::Solo && state.plan.role != Role::Party) || !state.hasHome || state.errand == 2 || state.errand == 4)
        return false;

    if (!bot.isAlive() || bot.isOnTaxi() || bot.GetTransport() != nullptr)
        return false;

    const uint32_t now = Util::getMSTime();

    if (profession.stage != GatherStage::None)
    {
        if (isReached(now, profession.stageUntil))
        {
            // a fight came in between and the loot is still open: it is closed, so that the
            // node does not stay in use
            if (profession.stage == GatherStage::Casting && bot.getLootGuid() == profession.targetGuid)
            {
                profession.stage = GatherStage::TakeLoot;
                profession.stageUntil = now + TaskTime;
                queueGatherTask(bot, GatherStage::TakeLoot);
                return true;
            }

            // it did not get there
            resetGather(profession, profession.stage == GatherStage::ToTarget);
            return false;
        }

        switch (profession.stage)
        {
            case GatherStage::ToTarget:
            {
                const LocationVector own = bot.GetPosition();
                if (distance2d(own, profession.targetPos) <= UseRange)
                {
                    // above or below it, on a ledge or in a cave
                    if (std::fabs(own.z - profession.targetPos.z) > UseRange * 2.0f)
                    {
                        resetGather(profession, true);
                        return false;
                    }

                    if (!bot.movespline->Finalized())
                        bot.stopMoving();

                    bot.setFacing(bot.getAbsoluteAngle(profession.targetPos));

                    profession.stage = GatherStage::StartCast;
                    profession.stageUntil = now + TaskTime;
                    queueGatherTask(bot, GatherStage::StartCast);
                    return true;
                }

                // what it did before is broken off once
                if (!profession.walking && !bot.movespline->Finalized())
                    bot.stopMoving();

                profession.walking = true;
                if (walkTo(bot, state, profession.targetPos, StopBefore))
                    return true;

                // no way to it
                resetGather(profession, true);
                return false;
            }

            case GatherStage::Casting:
            {
                if (bot.isCastingSpell())
                    return true;

                // the spell has opened the loot of the node or the corpse
                if (bot.getLootGuid() == profession.targetGuid)
                {
                    // it kneels there for a moment, for everybody to see
                    if (profession.openUntil == 0)
                        profession.openUntil = std::max<uint32_t>(now + BotMgr::getLootTime(), 1);

                    if (!isReached(now, profession.openUntil))
                        return true;

                    profession.stage = GatherStage::TakeLoot;
                    profession.stageUntil = now + TaskTime;
                    queueGatherTask(bot, GatherStage::TakeLoot);
                    return true;
                }

                // interrupted
                resetGather(profession, false);
                return false;
            }

            default:
                // the task of the map has not run yet
                return true;
        }
    }

    // the hide of what was killed, when the corpse is looted
    if (profession.skinGuid != 0)
    {
        Creature* corpse = isReached(now, profession.skinUntil) ? nullptr : bot.getWorldMapCreature(profession.skinGuid);
        if (corpse == nullptr || corpse->isAlive() || corpse->Skinned || !corpse->hasUnitFlags(UNIT_FLAG_SKINNABLE))
        {
            profession.skinGuid = 0;
        }
        else if (corpse->loot.isLooted())
        {
            profession.skinGuid = 0;
            profession.targetGuid = corpse->getGuid();
            profession.targetIsCorpse = true;
            profession.targetPos = corpse->GetPosition();
            profession.walking = false;
            profession.stage = GatherStage::ToTarget;
            profession.stageUntil = now + WalkTime;
            return true;
        }
    }

    // a node, looked for every few seconds
    if (nodeLockType(profession.gatherSkill) == 0 || !isReached(now, profession.scanAt))
        return false;

    profession.scanAt = now + ScanTime + Util::getRandomUInt(ScanTime / 2);

    if (!findNode(bot, profession))
        return false;

    profession.stageUntil = now + WalkTime;
    return true;
}

bool BotProfession::findNode(Player& bot, ProfessionState& profession) const
{
    thread_local std::vector<GameObject*> s_objects;
    s_objects.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<GameObject>(bot.GetPosition(), worldConfig.bots.professionGatherRange, s_objects);

    const uint32_t skill = bot.getSkillLineCurrent(profession.gatherSkill);
    const LocationVector own = bot.GetPosition();

    GameObject* best = nullptr;
    float bestDistance = 0.0f;

    for (GameObject* object : s_objects)
    {
        if (object == nullptr || !object->IsInWorld() || object->getGoType() != GAMEOBJECT_TYPE_CHEST)
            continue;

        const auto node = m_nodes.find(object->getEntry());
        if (node == m_nodes.end() || node->second.skill != profession.gatherSkill || node->second.requiredSkill > skill)
            continue;

        // somebody has it open, or it is not there for the bot
        if (object->getLootState() != GO_READY || !bot.isInSamePhase(object))
            continue;

        const uint64_t guid = object->getGuid();
        if (std::find(std::begin(profession.skipped), std::end(profession.skipped), guid) != std::end(profession.skipped))
            continue;

        const LocationVector position = object->GetPosition();
        if (std::fabs(position.z - own.z) > MaxHeightDifference)
            continue;

        const float distance = distance2d(own, position);
        if (best != nullptr && distance >= bestDistance)
            continue;

        best = object;
        bestDistance = distance;
    }

    if (best == nullptr)
        return false;

    profession.targetGuid = best->getGuid();
    profession.targetIsCorpse = false;
    profession.targetPos = best->GetPosition();
    profession.walking = false;

    // under water: a bot does not dive
    const float water = bot.getWorldMap()->getWaterLevel(profession.targetPos.x, profession.targetPos.y);
    if (water > -5000.0f && water > profession.targetPos.z + MaxWaterDepth)
    {
        resetGather(profession, true);
        return false;
    }

    profession.stage = GatherStage::ToTarget;
    return true;
}

void BotProfession::queueGatherTask(Player& bot, GatherStage stage) const
{
    // The cast on a node and the loot of it change the game object, which everybody around
    // uses. A player does this with a packet, which its map handles between two updates and
    // not in the update of the player. The same is done here.
    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();

    map->queueMapTask([map, guidLow, stage]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || player->getSession() == nullptr)
            return;

        BotState* state = player->getSession()->getBotState();
        if (state == nullptr || state->profession.stage != stage)
            return;

        if (stage == GatherStage::StartCast)
            sBotProfession.startCast(*player, *state);
        else if (stage == GatherStage::TakeLoot)
            sBotProfession.takeLoot(*player, *state);
    });
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread, between two updates: at the node or the corpse

void BotProfession::startCast(Player& bot, BotState& state)
{
    ProfessionState& profession = state.profession;

    if (m_stopped.load() || profession.gatherSpell == nullptr || !bot.isAlive() || bot.isInCombat() || bot.isCastingSpell())
    {
        resetGather(profession, false);
        return;
    }

    SpellCastTargets targets;

    if (profession.targetIsCorpse)
    {
        // only what the bot or its party killed
        Creature* corpse = bot.getWorldMapCreature(profession.targetGuid);
        if (corpse == nullptr || corpse->isAlive() || corpse->Skinned || !corpse->isTaggedByPlayerOrItsGroup(&bot))
        {
            resetGather(profession, false);
            return;
        }

        targets.setUnitTarget(profession.targetGuid);
    }
    else
    {
        // gone, or somebody else was faster
        GameObject* node = bot.getWorldMapGameObject(profession.targetGuid);
        if (node == nullptr || !node->IsInWorld() || node->getLootState() != GO_READY)
        {
            resetGather(profession, false);
            return;
        }

        targets.setGameObjectTarget(profession.targetGuid);
    }

    // the spell a client casts on it, with its cast time
    Spell* spell = sSpellMgr.newSpell(&bot, profession.gatherSpell, false, nullptr);
    if (spell == nullptr || spell->prepare(&targets) != SPELL_CAST_SUCCESS)
    {
        resetGather(profession, true);
        return;
    }

    profession.stage = GatherStage::Casting;
    profession.stageUntil = Util::getMSTime() + CastTime;
}

void BotProfession::takeLoot(Player& bot, BotState& state)
{
    ProfessionState& profession = state.profession;

    const uint64_t guid = profession.targetGuid;
    const bool isCorpse = profession.targetIsCorpse;
    resetGather(profession, false);

    // the loot window was closed in the meantime
    if (guid == 0 || bot.getLootGuid() != guid)
        return;

    if (isCorpse)
    {
        Creature* corpse = bot.getWorldMapCreature(guid);
        if (corpse != nullptr && bot.CalcDistance(corpse) <= LootRange)
        {
            takeItems(bot, state, corpse->loot);
            ++m_skinned;
        }
    }
    else
    {
        GameObject* node = bot.getWorldMapGameObject(guid);
        if (node != nullptr && node->IsLootable() && bot.CalcDistance(node) <= LootRange)
        {
            takeItems(bot, state, static_cast<GameObject_Lootable*>(node)->loot);
            ++m_gathered;
        }
    }

    // what a client does when it closes the window: an empty node goes away and comes back later
    sBotMgr.releaseLoot(bot, guid);
}

void BotProfession::takeItems(Player& bot, BotState& state, Loot& loot) const
{
    if (!bot.isAlive())
        return;

    // what the party rolls for is answered like the loot of a creature
    if (bot.getGroup() != nullptr)
    {
        const bool needOnUpgrades = worldConfig.bots.upgradeGear && worldConfig.bots.needOnUpgrades;
        for (LootItem& lootItem : loot.items)
        {
            if (lootItem.roll == nullptr || lootItem.itemproto == nullptr)
                continue;

            if (bot.getItemInterface()->CanReceiveItem(lootItem.itemproto, lootItem.count) != 0)
                continue;

            lootItem.playerRolled(&bot, Bots::lootRollChoice(bot, state.combatRole, *lootItem.itemproto, needOnUpgrades));
        }
    }

    const uint8_t slots = loot.getMaxSlotInLootFor(&bot);
    for (uint8_t slot = 0; slot < slots; ++slot)
    {
        Item const* looted = bot.storeNewLootItem(slot, &loot);

        // something to wear: the next think looks whether it is better than what the bot has
        if (looted != nullptr && looted->getItemProperties() != nullptr && looted->getItemProperties()->InventoryType != INVTYPE_NON_EQUIP)
            state.gearTimer = 0;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread, in the update of the bot: crafting in a town

void BotProfession::beginVisit(Player& /*bot*/, BotState& state) const
{
    ProfessionState& profession = state.profession;
    profession.craft = CraftStage::None;

    if (!worldConfig.bots.professionsEnabled || !m_built.load() || m_stopped.load())
        return;

    if (profession.gatherSkill == 0 && profession.craftSkill == 0 && !profession.hasSecondary)
        return;

    profession.craft = CraftStage::Begin;
    profession.craftUntil = Util::getMSTime() + CraftTime;
    profession.craftsLeft = worldConfig.bots.professionCraftsPerVisit;
    // bandages and meals besides what its craft makes
    if (profession.hasSecondary && profession.craftSkill != 0)
        profession.craftsLeft *= 2;
    profession.fireUntil = 0;
    profession.craftSpell = 0;
    profession.failedSpell = 0;
}

void BotProfession::beginCityVisit(Player& bot, BotState& state) const
{
    ProfessionState& profession = state.profession;
    if ((profession.craftSkill == 0 && !profession.hasSecondary) || profession.craft != CraftStage::None)
        return;

    const uint32_t now = Util::getMSTime();

    // not all bots of a city at the same time
    if (!profession.clockSet)
    {
        profession.clockSet = true;
        profession.nextCityCraftAt = now + 60000 + Util::getRandomUInt(840000);
        return;
    }

    if (!isReached(now, profession.nextCityCraftAt) || bot.isInCombat())
        return;

    profession.nextCityCraftAt = now + 600000 + Util::getRandomUInt(600000);
    beginVisit(bot, state);
}

bool BotProfession::craftStep(Player& bot, BotState& state)
{
    ProfessionState& profession = state.profession;
    if (profession.craft == CraftStage::None)
        return false;

    ItemInterface* items = bot.getItemInterface();
    const uint32_t now = Util::getMSTime();

    if (items == nullptr || !worldConfig.bots.professionsEnabled || m_stopped.load() || !bot.isAlive() || bot.isInCombat() || isReached(now, profession.craftUntil))
    {
        profession.craft = CraftStage::None;
        return false;
    }

    if (bot.isCastingSpell())
        return true;

    if (profession.craft == CraftStage::Begin)
    {
        // The trainer of the town: the rank, the recipes and the tools the skill of the bot
        // allows by now. Its skill has grown since the last visit.
        for (const uint16_t skill : { profession.gatherSkill, profession.craftSkill })
        {
            if (skill != 0)
                train(bot, skill, bot.getSkillLineCurrent(skill, false));
        }

        for (const uint16_t skill : SecondarySkills)
        {
            if (profession.hasSecondary && bot.hasSkillLine(skill))
                train(bot, skill, bot.getSkillLineCurrent(skill, false));
        }

        if (profession.gatherSkill != 0)
            profession.gatherSpell = gatherSpellOf(bot, profession.gatherSkill);

        profession.craft = CraftStage::Pick;
    }
    else if (profession.craft == CraftStage::Casting)
    {
        // the cast is over: it worked when the bot has more of the item than before
        if (items->GetItemCount(profession.craftItem) > profession.craftItemCount)
        {
            ++m_crafted;

            ItemProperties const* made = sMySQLStore.getItemProperties(profession.craftItem);
            if (made != nullptr && made->InventoryType != INVTYPE_NON_EQUIP)
                state.gearTimer = 0;
        }
        else
        {
            // one recipe may fail in a visit, the next one is tried
            if (profession.failedSpell != 0)
            {
                profession.craft = CraftStage::None;
                return false;
            }

            profession.failedSpell = profession.craftSpell;
        }

        if (profession.craftsLeft != 0)
            --profession.craftsLeft;

        profession.craft = CraftStage::Pick;
    }
    else if (profession.craft == CraftStage::ToFocus)
    {
        if (distance2d(bot.GetPosition(), profession.focusPos) > FocusReach)
        {
            // (no way to it: the limits of this stage end it)
            walkTo(bot, state, profession.focusPos, 2.0f);
            return true;
        }

        // at the anvil: the recipe is picked again, with what is in the bags now
        profession.craft = CraftStage::Pick;
    }
    else if (profession.craft == CraftStage::Lighting)
    {
        // it stands before its fire
        profession.fireUntil = now + FireTime;
        profession.firePos = bot.GetPosition();
        profession.craft = CraftStage::Pick;
    }

    if (profession.craftsLeft == 0)
    {
        profession.craft = CraftStage::None;
        return false;
    }

    FocusSpot const* focus = nullptr;
    bool needsFire = false;
    Recipe const* recipe = pickRecipe(bot, profession, focus, needsFire);
    if (recipe == nullptr)
    {
        profession.craft = CraftStage::None;
        return false;
    }

    if (state.sitting)
    {
        bot.setStandState(STANDSTATE_STAND);
        state.sitting = false;
    }

    if (focus != nullptr && distance2d(bot.GetPosition(), focus->pos) > FocusReach)
    {
        profession.focusPos = focus->pos;
        profession.craft = CraftStage::ToFocus;
        return true;
    }

    if (!bot.movespline->Finalized())
        bot.stopMoving();

    if (needsFire)
    {
        // the recipe is picked again when the fire burns
        if (bot.castSpell(&bot, m_fireSpell, false) == SPELL_CAST_SUCCESS)
        {
            profession.craft = CraftStage::Lighting;
            return true;
        }

        if (profession.failedSpell != 0)
        {
            profession.craft = CraftStage::None;
            return false;
        }

        profession.failedSpell = recipe->spell->getId();
        return true;
    }

    profession.craftSpell = recipe->spell->getId();
    profession.craftItem = recipe->item;
    profession.craftItemCount = items->GetItemCount(recipe->item);

    // the spell of the recipe: it takes the reagents, makes the item and may raise the skill
    if (bot.castSpell(&bot, recipe->spell, false) != SPELL_CAST_SUCCESS)
    {
        if (profession.failedSpell != 0)
        {
            profession.craft = CraftStage::None;
            return false;
        }

        profession.failedSpell = profession.craftSpell;
        return true;
    }

    profession.craft = CraftStage::Casting;
    return true;
}

BotProfession::Recipe const* BotProfession::pickRecipe(Player& bot, ProfessionState const& profession, FocusSpot const*& focus, bool& needsFire) const
{
    focus = nullptr;
    needsFire = false;

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return nullptr;

    // what is in the bags, counted once for all recipes
    thread_local std::vector<std::pair<uint32_t, uint32_t>> s_bags;
    s_bags.clear();

    const auto count = [](Item* item)
    {
        if (item == nullptr)
            return;

        const uint32_t entry = item->getEntry();
        const uint32_t amount = std::max<uint32_t>(1, item->getStackCount());

        for (auto& [knownEntry, knownAmount] : s_bags)
        {
            if (knownEntry == entry)
            {
                knownAmount += amount;
                return;
            }
        }

        s_bags.emplace_back(entry, amount);
    };

    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        count(items->GetInventoryItem(slot));

    for (int16_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Item* bag = items->GetInventoryItem(bagSlot);
        if (bag == nullptr || !bag->isContainer() || bag->getItemProperties() == nullptr)
            continue;

        for (uint32_t slot = 0; slot < bag->getItemProperties()->ContainerSlots; ++slot)
            count(static_cast<Container*>(bag)->getItem(static_cast<int16_t>(slot)));
    }

    if (s_bags.empty())
        return nullptr;

    const auto hasReagents = [](SpellInfo const& spell)
    {
        for (uint8_t i = 0; i < MAX_SPELL_REAGENTS; ++i)
        {
            if (spell.getReagent(i) <= 0 || spell.getReagentCount(i) == 0)
                continue;

            const auto entry = static_cast<uint32_t>(spell.getReagent(i));
            const auto found = std::find_if(s_bags.begin(), s_bags.end(), [entry](std::pair<uint32_t, uint32_t> const& stack) { return stack.first == entry; });
            if (found == s_bags.end() || found->second < spell.getReagentCount(i))
                return false;
        }

        return true;
    };

    const bool hasToolKinds = WoW::isServerExpansionAtLeast(WoW::Expansion::_TBC);
    const auto hasTools = [&bot, items, hasToolKinds](SpellInfo const& spell)
    {
        for (uint8_t i = 0; i < MAX_SPELL_TOTEMS; ++i)
        {
            if (spell.getTotem(i) != 0 && !bot.hasItem(spell.getTotem(i)))
                return false;
        }

        if (!hasToolKinds)
            return true;

        for (uint8_t i = 0; i < MAX_SPELL_TOTEM_CATEGORIES; ++i)
        {
            if (spell.getTotemCategory(i) != 0 && !items->hasItemForTotemCategory(spell.getTotemCategory(i)))
                return false;
        }

        return true;
    };

    // What cannot raise the skill any more is made only when nothing else can be made. The
    // bars before what is made of them: the recipes of the gathering profession come first.
    Recipe const* fallback = nullptr;
    FocusSpot const* fallbackFocus = nullptr;
    bool fallbackNeedsFire = false;

    // a fire of its own: it burns, or the bot can light one
    const uint32_t fireFocus = m_fireSpell != nullptr ? litFocus(*m_fireSpell) : 0;
    const bool burns = profession.fireUntil != 0 && !isReached(Util::getMSTime(), profession.fireUntil) && distance2d(bot.GetPosition(), profession.firePos) <= FireReach;

    for (const uint16_t skill : { profession.gatherSkill, profession.craftSkill, static_cast<uint16_t>(SKILL_FIRST_AID), static_cast<uint16_t>(SKILL_COOKING) })
    {
        if (isSecondaryProfession(skill) && (!profession.hasSecondary || !bot.hasSkillLine(skill)))
            continue;

        Profession const* known = professionOf(skill);
        if (known == nullptr)
            continue;

        const uint32_t value = bot.getSkillLineCurrent(skill, false);

        for (Recipe const& recipe : known->recipes)
        {
            if (recipe.requiredSkill > value || recipe.spell->getId() == profession.failedSpell)
                continue;

            const bool teaches = value < recipe.grey;
            if (!teaches && fallback != nullptr)
                continue;

            if (!hasReagents(*recipe.spell) || !bot.hasSpell(recipe.spell->getId()))
                continue;

            if (recipe.needsTools && !hasTools(*recipe.spell))
                continue;

            FocusSpot const* spot = nullptr;
            bool lightsFire = false;
            if (recipe.focus != 0 && !(burns && recipe.focus == fireFocus))
            {
                spot = nearestFocus(bot, recipe.focus);
                if (spot == nullptr)
                {
                    lightsFire = recipe.focus == fireFocus && bot.hasSpell(m_fireSpell->getId()) && hasReagents(*m_fireSpell) && hasTools(*m_fireSpell);
                    if (!lightsFire)
                        continue;
                }
            }

            if (teaches)
            {
                needsFire = lightsFire;
                focus = spot;
                return &recipe;
            }

            fallback = &recipe;
            fallbackFocus = spot;
            fallbackNeedsFire = lightsFire;
        }
    }

    needsFire = fallbackNeedsFire;
    focus = fallbackFocus;
    return fallback;
}

BotProfession::FocusSpot const* BotProfession::nearestFocus(Player const& bot, uint32_t focus) const
{
    const auto spots = m_focusSpots.find(focus);
    if (spots == m_focusSpots.end())
        return nullptr;

    const uint32_t mapId = bot.GetMapId();
    const LocationVector own = bot.GetPosition();

    FocusSpot const* nearest = nullptr;
    float nearestDistance = FocusRange;

    for (FocusSpot const& spot : spots->second)
    {
        if (spot.mapId != mapId)
            continue;

        const float distance = distance2d(own, spot.pos);
        if (distance >= nearestDistance)
            continue;

        nearest = &spot;
        nearestDistance = distance;
    }

    return nearest;
}
