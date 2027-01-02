/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotUpkeep.hpp"
#include "BotMgr.hpp"
#include "BotProfession.hpp"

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
#include "Objects/Units/Creatures/CreatureDefines.hpp"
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
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <set>

using namespace Bots;

namespace
{
    constexpr uint32_t HearthstoneEntry = 6948;

    // for flying in Northrend, in the old world from 4.x on, and in Pandaria
    constexpr uint32_t FlyingLicences[] = { 54197, 90267, 115913 };

    constexpr uint32_t MountRetry = 15000;      // ms after a mount spell that did not work
    constexpr uint32_t RoomWanted = 8;          // free slots below which it brings materials to the bank
    constexpr uint32_t AmmoLow = 200;           // shots below which the bot buys more
    constexpr uint32_t AmmoWanted = 600;
    constexpr float TownRange = 60.0f;          // yards around the bot in which it talks to somebody
    constexpr float HomeNear = 300.0f;          // its home is here already
    constexpr float HearthMin = 600.0f;         // yards below which it walks home

    bool hasBanker(Player& bot)
    {
        thread_local std::vector<Creature*> s_around;
        s_around.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), TownRange, s_around);

        return std::any_of(s_around.begin(), s_around.end(), [&bot](Creature* creature)
        {
            return creature != nullptr && creature->IsInWorld() && creature->isAlive() && creature->isBanker() && !creature->isHostileTo(&bot);
        });
    }

    /// From one slot to another, as the bank does it for a player. What finds no place goes back.
    bool moveStack(ItemInterface& items, int16_t container, int16_t slot, SlotResult const& target)
    {
        if (!target.Result)
            return false;

        auto holder = items.SafeRemoveAndRetreiveItemFromSlot(container, slot, false);
        if (holder == nullptr)
            return false;

        auto [result, returned] = items.SafeAddItem(std::move(holder), target.ContainerSlot, target.Slot);
        if (result)
            return true;

        items.SafeAddItem(std::move(returned), container, slot);
        return false;
    }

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

    /// one speed a mount has, with the riding skill for it
    struct MountRank
    {
        uint32_t riding = 0;
        uint32_t speed = 0;         // percent
        bool isFlying = false;
    };

    /// From 4.x on the spell of a mount has no speed, only a type. The speed is that of the best
    /// capability of the type the rider has the skill, the place and the spell for.
    uint32_t readRanks(SpellInfo const& spell, std::unordered_map<uint32_t, uint32_t> const& licences, std::vector<MountRank>& ranks)
    {
        ranks.clear();
        if (!WoW::isServerExpansionAtLeast(WoW::Expansion::_Cata))
            return 0;

        uint32_t typeId = 0;
        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (spell.getEffectApplyAuraName(i) == SPELL_AURA_MOUNTED)
                typeId = static_cast<uint32_t>(std::max(spell.getEffectMiscValueB(i), 0));
        }

        auto const* type = typeId != 0 ? sMountTypeStore.lookupEntry(typeId) : nullptr;
        if (type == nullptr)
            return 0;

        for (const uint32_t capabilityId : type->capabilities)
        {
            auto const* capability = capabilityId != 0 ? sMountCapabilityStore.lookupEntry(capabilityId) : nullptr;
            SpellInfo const* speedSpell = capability != nullptr && capability->speedModSpell != 0 ? sSpellMgr.getSpellInfo(capability->speedModSpell) : nullptr;
            if (speedSpell == nullptr)
                continue;

            // not one that only swims, and none for a single place
            if ((capability->flag & 0x3) == 0 || capability->reqArea != 0 || capability->reqAura != 0)
                continue;

            MountRank rank;
            rank.riding = capability->reqRidingSkill;
            for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
            {
                const uint32_t aura = speedSpell->getEffectApplyAuraName(i);
                if (aura == SPELL_AURA_ENABLE_FLIGHT2)
                {
                    rank.isFlying = true;
                    rank.speed = static_cast<uint32_t>(std::max(speedSpell->calculateEffectValue(i), 0));
                }
                else if (aura == SPELL_AURA_MOD_INCREASE_MOUNTED_SPEED && !rank.isFlying)
                {
                    rank.speed = static_cast<uint32_t>(std::max(speedSpell->calculateEffectValue(i), 0));
                }
            }

            // a flying speed is listed once for every continent, one on the ground is for all of them
            if (rank.speed == 0 || (rank.isFlying ? capability->reqSpell != 0 && !licences.contains(capability->reqSpell)
                : capability->reqSpell != 0 || capability->reqMap != std::numeric_limits<uint32_t>::max()))
            {
                continue;
            }

            if (std::none_of(ranks.begin(), ranks.end(), [&rank](MountRank const& other) { return other.riding == rank.riding && other.speed == rank.speed && other.isFlying == rank.isFlying; }))
                ranks.push_back(rank);
        }

        // what flies is not ridden on the ground: it would take off on its own
        if (std::any_of(ranks.begin(), ranks.end(), [](MountRank const& rank) { return rank.isFlying; }))
            std::erase_if(ranks, [](MountRank const& rank) { return !rank.isFlying; });

        return typeId;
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
                if (spell != nullptr && std::find(std::begin(FlyingLicences), std::end(FlyingLicences), spell->getId()) != std::end(FlyingLicences))
                {
                    const auto [known, isNew] = m_licences.try_emplace(spell->getId(), trainerSpell.requiredLevel);
                    if (!isNew)
                        known->second = std::min(known->second, trainerSpell.requiredLevel);
                }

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

    uint32_t groundMounts = 0;
    uint32_t flyingMounts = 0;
    std::vector<MountRank> ranks;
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
            if (spell == nullptr)
                continue;

            const uint32_t type = readRanks(*spell, m_licences, ranks);
            if (type == 0)
            {
                // the speed is in the spell itself
                const uint32_t flying = flyingSpeed(*spell);
                const uint32_t speed = flying != 0 ? flying : mountSpeed(*spell);
                if (speed != 0)
                    ranks.push_back({ properties->RequiredSkill == SKILL_RIDING ? properties->RequiredSkillRank : flying != 0 ? 225u : 75u, speed, flying != 0 });
            }
            if (ranks.empty())
                continue;

            Mount mount;
            mount.spell = spell->getId();
            mount.type = type;
            mount.races = properties->AllowableRace;
            mount.classes = properties->AllowableClass;
            mount.faction = properties->RequiredFaction;
            mount.standing = properties->RequiredFactionStanding;
            mount.item = entry;
            mount.price = properties->BuyPrice;
            mount.isTaught = itemSpell.Id != properties->Spells[0].Id;
            m_mountItems.insert(entry);
            for (MountRank const& rank : ranks)
            {
                mount.speed = rank.speed;
                mount.riding = std::max<uint32_t>(std::max<uint32_t>(rank.riding, rank.isFlying ? 225 : 75), properties->RequiredSkill == SKILL_RIDING ? properties->RequiredSkillRank : 0);
                mount.level = std::max(properties->RequiredLevel, ridingLevel(mount.riding));
                (rank.isFlying ? m_flyingMounts : m_mounts).push_back(mount);
            }

            ++(ranks.front().isFlying ? flyingMounts : groundMounts);
            break;
        }
    }

    sLogger.info("TestBots : upkeep: {} mounts, {} that fly, {} ranks of riding, {} kinds of bags", groundMounts, flyingMounts, m_ridingRanks.size(), m_bags.size());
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
    if (skillValue > 300)
        return 80;

    if (skillValue > 150)
        return skillValue <= 225 && WoW::isServerExpansionAtLeast(WoW::Expansion::_WotLK) ? 60 : 70;

    if (WoW::isServerExpansionAtLeast(WoW::Expansion::_WotLK))
        return skillValue <= 75 ? 20 : 40;

    return skillValue <= 75 ? 40 : 60;
}

void BotUpkeep::prepare(Player& bot, BotState& state) const
{
    state.upkeep = UpkeepState{};
    chooseMounts(bot, state);

    // what the trainers of the continents teach
    if (worldConfig.bots.earnedProgress || state.upkeep.flySpell == 0)
        return;

    for (auto const& [licence, level] : m_licences)
    {
        if (bot.getLevel() >= level && !bot.hasSpell(licence))
            bot.addSpell(licence);
    }
}

void BotUpkeep::chooseMounts(Player& bot, BotState& state) const
{
    state.upkeep.mountSpell = 0;
    state.upkeep.flySpell = 0;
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
    state.upkeep.flyType = flying->type;
    state.upkeep.flyCastTime = std::max<uint32_t>(getCastTime(sSpellCastTimesStore.lookupEntry(spell->getCastingTimeIndex())), 1);
}

void BotUpkeep::refreshMounts(Player& bot, BotState& state) const
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr || bot.isMounted() || bot.isInCombat())
        return;

    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END && !bot.isCastingSpell(); ++slot)
    {
        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr || !isMountItem(item->getEntry()))
            continue;

        const auto teaches = [&bot, item](Mount const& mount) { return mount.item == item->getEntry() && mount.isTaught && isForBot(bot, mount) && canRide(bot, mount) && !owns(bot, mount); };
        if (std::none_of(m_mounts.begin(), m_mounts.end(), teaches) && std::none_of(m_flyingMounts.begin(), m_flyingMounts.end(), teaches))
            continue;

        // the spell of the item, cast by the bot with the item as its caster
        SpellInfo const* spellInfo = sSpellMgr.getSpellInfo(static_cast<uint32_t>(item->getItemProperties()->Spells[0].Id));
        if (spellInfo == nullptr)
            continue;

        if (!bot.movespline->Finalized())
            bot.stopMoving();

        Spell* spell = sSpellMgr.newSpell(&bot, spellInfo, false, nullptr);
        if (spell == nullptr)
            continue;

        spell->setItemCaster(item);
        SpellCastTargets targets(bot.getGuid());
        spell->prepare(&targets);
    }

    chooseMounts(bot, state);
}

bool BotUpkeep::isForBot(Player& bot, Mount const& mount)
{
    if (mount.level > bot.getLevel())
        return false;

    if (mount.races > 0 && (static_cast<uint32_t>(mount.races) & bot.getRaceMask()) == 0)
        return false;

    if (mount.classes > 0 && (static_cast<uint64_t>(mount.classes) & bot.getClassMask()) == 0)
        return false;

    return mount.faction == 0 || static_cast<uint32_t>(bot.getFactionStandingRank(mount.faction)) >= mount.standing;
}

bool BotUpkeep::owns(Player& bot, Mount const& mount)
{
    return bot.hasSpell(mount.spell) || (!mount.isTaught && bot.getItemInterface() != nullptr && bot.getItemInterface()->GetItemCount(mount.item) != 0);
}

bool BotUpkeep::canRide(Player& bot, Mount const& mount)
{
    return bot.hasSkillLine(SKILL_RIDING) && bot.getSkillLineCurrent(SKILL_RIDING) >= mount.riding;
}

std::vector<uint32_t> BotUpkeep::findMountsToBuy(Player& bot, uint64_t budget) const
{
    std::vector<uint32_t> found;
    for (auto const* mounts : { &m_mounts, &m_flyingMounts })
    {
        if (mounts == &m_flyingMounts && !worldConfig.bots.flyingMounts)
            continue;

        // (the speed of one goes with the skill from 4.x on: what it has is as good then)
        uint32_t speed = 0;
        for (Mount const& mount : *mounts)
        {
            if (isForBot(bot, mount) && canRide(bot, mount) && owns(bot, mount))
                speed = std::max(speed, mount.speed);
        }

        std::vector<uint32_t> better;
        for (Mount const& mount : *mounts)
        {
            if (mount.price > budget || mount.speed <= speed || !isForBot(bot, mount) || !canRide(bot, mount))
                continue;

            better.push_back(mount.item);
        }
        found.insert(found.end(), better.begin(), better.end());
    }

    return found;
}

bool BotUpkeep::buyMount(Player& bot, BotState& state, Creature& vendor, uint64_t budget) const
{
    ItemInterface* items = bot.getItemInterface();
    auto const* offers = sObjectMgr.getVendorList(vendor.getEntry());
    if (items == nullptr || offers == nullptr)
        return false;

    // of several always the same one
    std::vector<uint32_t> sold;
    for (const uint32_t item : findMountsToBuy(bot, budget))
    {
        if (items->GetItemCount(item) == 0 && std::any_of(offers->begin(), offers->end(), [item](CreatureItem const& offer) { return offer.itemid == item && offer.extended_cost == nullptr && offer.max_amount == 0; }))
            sold.push_back(item);
    }
    if (sold.empty())
        return false;

    const uint32_t chosen = sold[(bot.getGuidLow() * 2654435761u >> 8) % sold.size()];
    ItemProperties const* properties = sMySQLStore.getItemProperties(chosen);
    if (properties == nullptr || !bot.hasEnoughCoinage(properties->BuyPrice))
        return false;

    items->AddItemById(chosen, 1, 0);
    if (items->GetItemCount(chosen) == 0)
        return false;

    bot.modCoinage(-static_cast<int64_t>(properties->BuyPrice));
    refreshMounts(bot, state);
    return true;
}

bool BotUpkeep::isFlyingHere(Player& bot, UpkeepState const& upkeep)
{
    if (upkeep.flyType == 0)
        return true;

    auto const* capability = bot.getMountCapability(upkeep.flyType);
    SpellInfo const* speedSpell = capability != nullptr && capability->speedModSpell != 0 ? sSpellMgr.getSpellInfo(capability->speedModSpell) : nullptr;
    return speedSpell != nullptr && speedSpell->hasEffectApplyAuraName(SPELL_AURA_ENABLE_FLIGHT2);
}

BotUpkeep::Mount const* BotUpkeep::chooseMount(Player& bot, std::vector<Mount> const& mounts) const
{
    // the fastest it may have; of several always the same one
    std::vector<Mount const*> fitting;
    uint32_t speed = 0;
    for (Mount const& mount : mounts)
    {
        if (mount.speed < speed || !isForBot(bot, mount))
            continue;

        if (worldConfig.bots.earnedProgress && (!owns(bot, mount) || !canRide(bot, mount)))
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

    if (worldConfig.bots.earnedProgress)
        return &chosen;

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
    buyAmmo(bot);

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

void BotUpkeep::takeFromBank(Player& bot, BotState const& state)
{
    ItemInterface* items = bot.getItemInterface();
    const StockList stock = sBotProfession.wantedMaterials(bot, state);
    if (items == nullptr || stock.isEmpty() || !hasBanker(bot))
        return;

    for (int16_t slot = BANK_SLOT_ITEM_START; slot < BANK_SLOT_ITEM_END; ++slot)
    {
        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr || stock.getOpen(item->getEntry()) <= items->GetItemCount(item->getEntry()))
            continue;

        if (moveStack(*items, INVENTORY_SLOT_NOT_SET, slot, items->FindFreeInventorySlot(item->getItemProperties())))
            m_unbanked.fetch_add(1, std::memory_order_relaxed);
    }
}

void BotUpkeep::bringToBank(Player& bot, BotState const& state)
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr || items->CalculateFreeSlots(nullptr) >= RoomWanted)
        return;

    StockList stock = sBotProfession.wantedMaterials(bot, state);
    if (stock.isEmpty() || !hasBanker(bot))
        return;

    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr || !stock.keep(item->getEntry(), std::max<uint32_t>(1, item->getStackCount())))
            continue;

        if (moveStack(*items, INVENTORY_SLOT_NOT_SET, slot, items->FindFreeBankSlot(item->getItemProperties())))
            m_banked.fetch_add(1, std::memory_order_relaxed);
    }
}

void BotUpkeep::buyAmmo(Player& bot)
{
    ItemInterface* items = bot.getItemInterface();
    Item* weapon = items != nullptr ? items->GetInventoryItem(EQUIPMENT_SLOT_RANGED) : nullptr;
    const uint32_t kind = weapon != nullptr && weapon->getItemProperties() != nullptr ? weapon->getItemProperties()->AmmoType : 0;
    if (kind != ITEM_SUBCLASS_PROJECTILE_ARROW && kind != ITEM_SUBCLASS_PROJECTILE_BULLET)
        return;

    if (bot.getAmmoId() != 0 && items->GetItemCount(bot.getAmmoId()) >= AmmoLow)
        return;

    thread_local std::vector<Creature*> s_around;
    s_around.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), TownRange, s_around);

    ItemProperties const* best = nullptr;
    uint32_t lot = 1;
    const uint64_t budget = bot.getCoinage() / 2;
    for (Creature* vendor : s_around)
    {
        if (vendor == nullptr || !vendor->IsInWorld() || !vendor->isAlive() || !vendor->isVendor() || vendor->isHostileTo(&bot))
            continue;

        auto const* offers = sObjectMgr.getVendorList(vendor->getEntry());
        if (offers == nullptr)
            continue;

        for (CreatureItem const& offer : *offers)
        {
            ItemProperties const* ammo = offer.extended_cost == nullptr && offer.max_amount == 0 ? sMySQLStore.getItemProperties(offer.itemid) : nullptr;
            if (ammo == nullptr || ammo->Class != ITEM_CLASS_PROJECTILE || ammo->SubClass != kind || ammo->RequiredLevel > bot.getLevel() || ammo->BuyPrice > budget)
                continue;

            if (best == nullptr || ammo->RequiredLevel > best->RequiredLevel)
            {
                best = ammo;
                lot = std::max<uint32_t>(offer.amount, 1);
            }
        }
    }
    if (best == nullptr)
        return;

    const uint32_t lots = static_cast<uint32_t>(std::min<uint64_t>(AmmoWanted / lot + 1, best->BuyPrice != 0 ? budget / best->BuyPrice : AmmoWanted / lot + 1));
    const uint32_t before = items->GetItemCount(best->ItemId);
    items->AddItemById(best->ItemId, lots * lot, 0);
    const uint32_t added = items->GetItemCount(best->ItemId) - before;
    if (added == 0)
        return;

    bot.modCoinage(-static_cast<int64_t>((uint64_t{ best->BuyPrice } * added + lot - 1) / lot));
    bot.setAmmoId(best->ItemId);
}

UpkeepTotals BotUpkeep::getTotals() const
{
    UpkeepTotals totals;
    totals.mounted = m_mounted.load();
    totals.bags = m_bagsWorn.load();
    totals.repairTrips = m_repairTrips.load();
    totals.hearthstones = m_hearthstones.load();
    totals.banked = m_banked.load();
    totals.unbanked = m_unbanked.load();
    return totals;
}
