/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotUpkeep.hpp"
#include "BotMgr.hpp"

#include "Logging/Logger.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/ObjectMgr.hpp"
#include "Management/Skill.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Spell/Definitions/AuraEffects.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellCastTargets.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <set>

using namespace Bots;

namespace
{
    constexpr uint32_t HearthstoneEntry = 6948;
    constexpr uint32_t ColdWeatherFlying = 54197;
    constexpr uint32_t MountRetry = 15000;      // ms after a mount spell that did not work
    constexpr float TownRange = 60.0f;          // yards around the bot in which it talks to somebody
    constexpr float HomeNear = 300.0f;          // its home is here already
    constexpr float HearthMin = 600.0f;         // yards below which it walks home

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    /// speed on the ground that the spell of a mount gives, 0: it is none
    uint32_t mountSpeed(SpellInfo const& spell)
    {
        bool isMount = false;
        int32_t speed = 0;
        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            const uint32_t aura = spell.getEffectApplyAuraName(i);
            if (aura == SPELL_AURA_MOUNTED)
                isMount = true;
            else if (aura == SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED)
                speed = std::max(speed, spell.calculateEffectValue(i));
            else if (aura == SPELL_AURA_ENABLE_FLIGHT2)
                return 0;
        }

        return isMount && speed > 0 ? static_cast<uint32_t>(speed) : 0;
    }

    /// ... and in the air
    uint32_t flyingSpeed(SpellInfo const& spell)
    {
        bool isMount = false;
        int32_t speed = 0;
        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            const uint32_t aura = spell.getEffectApplyAuraName(i);
            if (aura == SPELL_AURA_MOUNTED)
                isMount = true;
            else if (aura == SPELL_AURA_ENABLE_FLIGHT2)
                speed = std::max(speed, spell.calculateEffectValue(i));
        }

        return isMount && speed > 0 ? static_cast<uint32_t>(speed) : 0;
    }

    int8_t emptyBagSlot(ItemInterface& items)
    {
        for (int16_t slot = INVENTORY_SLOT_BAG_START; slot < INVENTORY_SLOT_BAG_END; ++slot)
        {
            if (items.GetInventoryItem(slot) == nullptr)
                return static_cast<int8_t>(slot);
        }

        return ITEM_NO_SLOT_AVAILABLE;
    }

    bool isPlainBag(ItemProperties const& properties)
    {
        return properties.Class == ITEM_CLASS_CONTAINER && properties.SubClass == 0 && properties.ContainerSlots != 0;
    }
}

BotUpkeep& BotUpkeep::getInstance()
{
    static BotUpkeep mInstance;
    return mInstance;
}

void BotUpkeep::build()
{
    // what the vendors sell for money, and the riding the trainers teach
    std::set<uint32_t> sold;
    for (const auto& [entry, properties] : *sMySQLStore.getCreaturePropertiesStore())
    {
        if (auto const* offers = sObjectMgr.getVendorList(entry))
        {
            for (CreatureItem const& offer : *offers)
            {
                if (offer.extended_cost == nullptr)
                    sold.insert(offer.itemid);
            }
        }

        Trainer const* trainer = sObjectMgr.getTrainer(entry);
        auto const* spells = trainer != nullptr && trainer->spellset_id != 0 ? sObjectMgr.getTrainerSpellSetById(trainer->spellset_id) : nullptr;
        if (spells == nullptr)
            continue;

        for (TrainerSpell const& trainerSpell : *spells)
        {
            for (SpellInfo const* spell : { trainerSpell.castRealSpell, trainerSpell.learnSpell, trainerSpell.castSpell })
            {
                if (spell != nullptr && spell->getId() == ColdWeatherFlying)
                    m_coldWeatherLevel = m_coldWeatherLevel == 0 ? trainerSpell.requiredLevel : std::min(m_coldWeatherLevel, trainerSpell.requiredLevel);

                for (uint8_t i = 0; spell != nullptr && i < MAX_SPELL_EFFECTS; ++i)
                {
                    const bool isRank = spell->getEffect(i) == SPELL_EFFECT_SKILL || spell->getEffect(i) == SPELL_EFFECT_SKILL_STEP;
                    const int32_t step = isRank && spell->getEffectMiscValue(i) == SKILL_RIDING ? spell->calculateEffectValue(i) : 0;
                    if (step < 1 || step > 10)
                        continue;

                    const auto known = std::find_if(m_ridingRanks.begin(), m_ridingRanks.end(), [step](RidingRank const& rank) { return rank.step == step; });
                    if (known == m_ridingRanks.end())
                        m_ridingRanks.push_back({ trainerSpell.requiredLevel, static_cast<uint16_t>(step) });
                    else
                        known->level = std::min(known->level, trainerSpell.requiredLevel);
                }
            }
        }
    }
    std::sort(m_ridingRanks.begin(), m_ridingRanks.end(), [](RidingRank const& left, RidingRank const& right) { return left.step < right.step; });

    for (const uint32_t entry : sold)
    {
        ItemProperties const* properties = sMySQLStore.getItemProperties(entry);
        if (properties == nullptr || properties->BuyPrice == 0)
            continue;

        if (isPlainBag(*properties))
        {
            m_bags[entry] = properties->ContainerSlots;
            continue;
        }

        // (from 3.x on the item teaches the spell, before that it casts it)
        for (auto const& itemSpell : properties->Spells)
        {
            SpellInfo const* spell = itemSpell.Id > 0 ? sSpellMgr.getSpellInfo(static_cast<uint32_t>(itemSpell.Id)) : nullptr;
            const uint32_t flying = spell != nullptr ? flyingSpeed(*spell) : 0;
            const uint32_t speed = flying == 0 && spell != nullptr ? mountSpeed(*spell) : flying;
            if (speed == 0)
                continue;

            Mount mount;
            mount.spell = spell->getId();
            mount.speed = speed;
            mount.riding = properties->RequiredSkill == SKILL_RIDING ? properties->RequiredSkillRank : flying != 0 ? 225 : 75;
            mount.level = std::max(properties->RequiredLevel, ridingLevel(mount.riding));
            mount.races = properties->AllowableRace;
            mount.classes = properties->AllowableClass;
            mount.faction = properties->RequiredFaction;
            mount.standing = properties->RequiredFactionStanding;
            (flying != 0 ? m_flyingMounts : m_mounts).push_back(mount);
            break;
        }
    }

    sLogger.info("TestBots : upkeep: {} mounts, {} that fly, {} ranks of riding, {} kinds of bags", m_mounts.size(), m_flyingMounts.size(), m_ridingRanks.size(), m_bags.size());
}

// The level from which on a player can have that much of the skill.
uint32_t BotUpkeep::ridingLevel(uint32_t skillValue) const
{
    for (RidingRank const& rank : m_ridingRanks)
    {
        if (rank.step * 75u >= skillValue)
            return rank.level;
    }

    // no trainer teaches it: as the game had it
    if (skillValue > 150)
        return skillValue <= 225 && WoW::isServerExpansionAtLeast(WoW::Expansion::_WotLK) ? 60 : 70;

    if (WoW::isServerExpansionAtLeast(WoW::Expansion::_WotLK))
        return skillValue <= 75 ? 20 : 40;

    return skillValue <= 75 ? 40 : 60;
}

void BotUpkeep::prepare(Player& bot, BotState& state) const
{
    state.upkeep = UpkeepState{};
    if (!worldConfig.bots.mounted || !worldConfig.bots.realMounts)
        return;

    if (Mount const* ground = chooseMount(bot, m_mounts))
    {
        state.upkeep.mountSpell = ground->spell;
        state.upkeep.mountSpeed = ground->speed;
    }

    if (!worldConfig.bots.flyingMounts)
        return;

    Mount const* flying = chooseMount(bot, m_flyingMounts);
    SpellInfo const* spell = flying != nullptr ? sSpellMgr.getSpellInfo(flying->spell) : nullptr;
    if (spell == nullptr)
        return;

    state.upkeep.flySpell = flying->spell;
    state.upkeep.flySpeed = flying->speed;
    state.upkeep.flyCastTime = std::max<uint32_t>(getCastTime(sSpellCastTimesStore.lookupEntry(spell->getCastingTimeIndex())), 1);

    // what the trainer in Northrend teaches
    if (m_coldWeatherLevel != 0 && bot.getLevel() >= m_coldWeatherLevel && !bot.hasSpell(ColdWeatherFlying))
        bot.addSpell(ColdWeatherFlying);
}

BotUpkeep::Mount const* BotUpkeep::chooseMount(Player& bot, std::vector<Mount> const& mounts) const
{
    const uint32_t level = bot.getLevel();
    const uint32_t raceMask = bot.getRaceMask();
    const uint32_t classMask = bot.getClassMask();

    // the fastest it may have; of several always the same one
    std::vector<Mount const*> fitting;
    uint32_t speed = 0;
    for (Mount const& mount : mounts)
    {
        if (mount.level > level || mount.speed < speed)
            continue;

        if (mount.races > 0 && (static_cast<uint32_t>(mount.races) & raceMask) == 0)
            continue;

        if (mount.classes > 0 && (static_cast<uint64_t>(mount.classes) & classMask) == 0)
            continue;

        if (mount.faction != 0 && static_cast<uint32_t>(bot.getFactionStandingRank(mount.faction)) < mount.standing)
            continue;

        if (mount.speed > speed)
        {
            speed = mount.speed;
            fitting.clear();
        }
        fitting.push_back(&mount);
    }
    if (fitting.empty())
        return nullptr;

    Mount const& chosen = *fitting[(bot.getGuidLow() * 2654435761u >> 8) % fitting.size()];

    const auto wanted = static_cast<uint16_t>((chosen.riding + 74) / 75 * 75);
    if (!bot.hasSkillLine(SKILL_RIDING))
        bot.addSkillLine(SKILL_RIDING, wanted, wanted);
    else if (bot.getSkillLineMax(SKILL_RIDING) < wanted)
        bot.applySkillStep(SKILL_RIDING, static_cast<uint16_t>(wanted / 75));

    if (const uint32_t current = bot.getSkillLineCurrent(SKILL_RIDING, false); current < wanted)
        bot.advanceSkillLine(SKILL_RIDING, static_cast<uint16_t>(wanted - current));

    return &chosen;
}

MountStep BotUpkeep::mount(Player& bot, BotState& state)
{
    return castMount(bot, state, state.upkeep.mountSpell, state.upkeep.mountAt);
}

MountStep BotUpkeep::mountFlying(Player& bot, BotState& state)
{
    if (bot.isMounted() && !bot.hasUnitMovementFlag(MOVEFLAG_CAN_FLY))
        sBotMgr.setMounted(bot, state, false);

    // (how long it does not try again after a failed one is up to the caller)
    uint32_t nextAt = 0;
    return castMount(bot, state, state.upkeep.flySpell, nextAt);
}

MountStep BotUpkeep::castMount(Player& bot, BotState& state, uint32_t spellId, uint32_t& nextAt)
{
    if (spellId == 0)
        return MountStep::None;

    if (bot.isMounted())
        return MountStep::Sits;

    if (bot.isCastingSpell())
        return MountStep::Casting;

    const uint32_t now = Util::getMSTime();
    if ((nextAt != 0 && !isReached(now, nextAt)) || bot.isInCombat() || bot.isInWater() || bot.GetTransport() != nullptr || !bot.isOutdoors())
        return MountStep::None;

    nextAt = std::max<uint32_t>(now + MountRetry, 1);

    // the cast ends when the bot moves
    if (!bot.movespline->Finalized())
        bot.stopMoving();

    sBotMgr.setSitting(bot, state, false);
    SpellInfo const* spell = sSpellMgr.getSpellInfo(spellId);
    if (spell == nullptr || bot.castSpell(&bot, spell, false) != SPELL_CAST_SUCCESS)
        return MountStep::None;

    m_mounted.fetch_add(1, std::memory_order_relaxed);
    return bot.isMounted() ? MountStep::Sits : MountStep::Casting;
}

uint32_t BotUpkeep::lowestDurability(Player& bot)
{
    ItemInterface* items = bot.getItemInterface();
    uint32_t lowest = 100;
    for (int16_t slot = EQUIPMENT_SLOT_START; items != nullptr && slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item const* item = items->GetInventoryItem(slot);
        if (item != nullptr && item->getMaxDurability() != 0)
            lowest = std::min(lowest, item->getDurability() * 100 / item->getMaxDurability());
    }

    return lowest;
}

bool BotUpkeep::needsRepair(Player& bot)
{
    if (worldConfig.bots.repairBelowPercent == 0 || lowestDurability(bot) >= worldConfig.bots.repairBelowPercent)
        return false;

    // no way to a town for what it cannot pay
    ItemInterface* items = bot.getItemInterface();
    for (int16_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr || item->getMaxDurability() == 0 || item->getDurability() >= item->getMaxDurability())
            continue;

        if (const uint32_t cost = item->repairItemCost(); cost != 0 && bot.hasEnoughCoinage(cost))
            return true;
    }

    return false;
}

bool BotUpkeep::useHearthstone(Player& bot)
{
    return worldConfig.bots.hearthBelowPercent != 0 && lowestDurability(bot) < worldConfig.bots.hearthBelowPercent && goHome(bot);
}

bool BotUpkeep::canGoHome(Player& bot)
{
    return findHearthstone(bot) != nullptr;
}

// The stone, when it can be used now.
Item* BotUpkeep::findHearthstone(Player& bot)
{
    // Only on its own map: a change of map must not happen in the update of the bot.
    if (bot.getBindMapId() != bot.GetMapId() || bot.isInCombat() || bot.isCastingSpell()
        || bot.GetPosition().getExactDist2dSq(bot.getBindPosition()) < HearthMin * HearthMin)
    {
        return nullptr;
    }

    ItemInterface* items = bot.getItemInterface();
    Item* stone = nullptr;
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; items != nullptr && slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        Item* item = items->GetInventoryItem(slot);
        if (item != nullptr && item->getEntry() == HearthstoneEntry)
            stone = item;
    }
    if (stone == nullptr || stone->getItemProperties() == nullptr || !bot.cooldownCanCast(stone->getItemProperties(), 0))
        return nullptr;

    return stone;
}

bool BotUpkeep::goHome(Player& bot)
{
    Item* stone = findHearthstone(bot);
    if (stone == nullptr)
        return false;

    const int32_t spellId = stone->getItemProperties()->Spells[0].Id;
    SpellInfo const* spellInfo = spellId > 0 ? sSpellMgr.getSpellInfo(static_cast<uint32_t>(spellId)) : nullptr;
    if (spellInfo == nullptr)
        return false;

    if (!bot.movespline->Finalized())
        bot.stopMoving();

    Spell* spell = sSpellMgr.newSpell(&bot, spellInfo, false, nullptr);
    if (spell == nullptr)
        return false;

    spell->setItemCaster(stone);
    SpellCastTargets targets(bot.getGuid());
    if (spell->prepare(&targets) != SPELL_CAST_SUCCESS)
        return false;

    m_hearthstones.fetch_add(1, std::memory_order_relaxed);
    return true;
}

void BotUpkeep::visitTown(Player& bot)
{
    if (worldConfig.bots.buyBags)
    {
        wearLootedBags(bot);
        buyBags(bot);
    }

    if (worldConfig.bots.hearthBelowPercent == 0)
        return;

    const LocationVector own = bot.GetPosition();
    if (bot.getBindMapId() == bot.GetMapId() && own.getExactDist2dSq(bot.getBindPosition()) < HomeNear * HomeNear)
        return;

    thread_local std::vector<Creature*> s_around;
    s_around.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(own, TownRange, s_around);
    for (Creature* creature : s_around)
    {
        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || !creature->isInnkeeper() || creature->isHostileTo(&bot))
            continue;

        bot.setBindPoint(own.x, own.y, own.z, own.o, bot.GetMapId(), bot.getZoneId());
        return;
    }
}

void BotUpkeep::wearLootedBags(Player& bot)
{
    ItemInterface* items = bot.getItemInterface();
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; items != nullptr && slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        const int8_t bagSlot = emptyBagSlot(*items);
        if (bagSlot == ITEM_NO_SLOT_AVAILABLE)
            return;

        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr || item->getItemProperties() == nullptr || !isPlainBag(*item->getItemProperties())
            || items->CanEquipItemInSlot2(INVENTORY_SLOT_NOT_SET, bagSlot, item) != 0)
        {
            continue;
        }

        items->SwapItemSlots(static_cast<int8_t>(slot), bagSlot);
        if (items->GetInventoryItem(bagSlot) == item)
            m_bagsWorn.fetch_add(1, std::memory_order_relaxed);
    }
}

void BotUpkeep::buyBags(Player& bot)
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr || emptyBagSlot(*items) == ITEM_NO_SLOT_AVAILABLE)
        return;

    thread_local std::vector<Creature*> s_around;
    s_around.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), TownRange, s_around);

    for (int8_t bagSlot = emptyBagSlot(*items); bagSlot != ITEM_NO_SLOT_AVAILABLE; bagSlot = emptyBagSlot(*items))
    {
        // a part of its money, so that the next repair stays paid for
        const uint64_t budget = bot.getCoinage() * worldConfig.bots.bagMoneyPercent / 100;

        ItemProperties const* best = nullptr;
        for (Creature* vendor : s_around)
        {
            if (vendor == nullptr || !vendor->IsInWorld() || !vendor->isAlive() || !vendor->isVendor() || vendor->isHostileTo(&bot))
                continue;

            auto const* offers = sObjectMgr.getVendorList(vendor->getEntry());
            if (offers == nullptr)
                continue;

            for (CreatureItem const& offer : *offers)
            {
                if (offer.extended_cost != nullptr || offer.max_amount != 0 || !m_bags.contains(offer.itemid))
                    continue;

                ItemProperties const* bag = sMySQLStore.getItemProperties(offer.itemid);
                if (bag == nullptr || bag->BuyPrice > budget || bag->RequiredLevel > bot.getLevel())
                    continue;

                if (best == nullptr || bag->ContainerSlots > best->ContainerSlots)
                    best = bag;
            }
        }
        if (best == nullptr)
            return;

        auto bag = sObjectMgr.createItem(best->ItemId, &bot);
        if (bag == nullptr)
            return;

        bag->setStackCount(1);
        items->SafeAddItem(std::move(bag), INVENTORY_SLOT_NOT_SET, bagSlot);
        if (items->GetInventoryItem(bagSlot) == nullptr)
            return;

        bot.modCoinage(-static_cast<int64_t>(best->BuyPrice));
        m_bagsWorn.fetch_add(1, std::memory_order_relaxed);
    }
}

UpkeepTotals BotUpkeep::getTotals() const
{
    UpkeepTotals totals;
    totals.mounted = m_mounted.load();
    totals.bags = m_bagsWorn.load();
    totals.repairTrips = m_repairTrips.load();
    totals.hearthstones = m_hearthstones.load();
    return totals;
}
