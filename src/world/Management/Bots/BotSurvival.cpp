/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotSurvival.hpp"
#include "BotMgr.hpp"

#include "Logging/Logger.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Container.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Spell/Definitions/AuraEffects.hpp"
#include "Spell/Definitions/AuraInterruptFlags.hpp"
#include "Spell/Definitions/PowerType.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/Definitions/SpellFamily.hpp"
#include "Spell/Definitions/SpellMechanics.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellCastTargets.hpp"
#include "Spell/SpellDefines.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

using namespace Bots;

namespace
{
    constexpr uint32_t PotionLookTime = 1000;       // ms between two looks for a potion
    constexpr uint32_t PotionPause = 120000;        // ms between two potions
    constexpr uint32_t BreakLookTime = 500;         // ... at what holds the bot
    constexpr uint32_t TrinketLookTime = 5000;
    constexpr uint32_t RacialLookTime = 2000;
    constexpr uint32_t BuffLookTime = 10000;
    constexpr uint32_t BuffDuration = 60000;        // ms the effect of a scroll or an elixir lasts at least
    constexpr uint32_t ShortRecovery = 30000;       // ms of cooldown an ability of a race has at least
    constexpr float AttackerRange = 40.0f;          // yards around the bot in which its attackers are looked for
    constexpr float CloseRange = 8.0f;              // yards an ability around the bot reaches
    constexpr uint8_t SeriousAbove = 35;            // percent of health of a victim that is worth a long cooldown
    constexpr uint8_t HurtBelow = 60;               // percent of health of a bot for which every fight is serious
    constexpr uint8_t VanishBelow = 50;             // percent of health of a bot that slips out of sight
    constexpr uint32_t FleeStepTime = 2000;         // ms between two pieces of the way of a bot that runs
    constexpr uint32_t FleeLonger = 3;          // times as long a bot runs when nobody hits it
    constexpr float FleeStep = 30.0f;               // yards of one piece
    constexpr float FleeClimb = 12.0f;              // yards up or down in one piece
    constexpr uint32_t MoveIdFlee = 0xB077;

    // health and mana in percent: the core has these effects, its list gives them no name
    constexpr uint32_t RestoreHealthPercent = SPELL_EFFECT_UNKNOWN_136;
    constexpr uint32_t RestorePowerPercent = SPELL_EFFECT_UNKNOWN_137;

    // points of a rating (hit, haste, critical strike)
    constexpr uint32_t AuraModRating = 189;

    /// wrap-safe: `now` has reached or passed `time`, 0 is always reached
    bool isReached(uint32_t now, uint32_t time)
    {
        return time == 0 || static_cast<int32_t>(now - time) >= 0;
    }

    uint32_t stamp(uint32_t time)
    {
        return std::max<uint32_t>(time, 1);
    }

    constexpr uint32_t mechanicBit(uint32_t mechanic)
    {
        return mechanic == 0 || mechanic > 32 ? 0 : 1u << (mechanic - 1);
    }

    constexpr uint32_t StunBits = mechanicBit(MECHANIC_STUNNED);
    constexpr uint32_t RootBits = mechanicBit(MECHANIC_ROOTED);
    constexpr uint32_t SlowBits = mechanicBit(MECHANIC_ENSNARED);
    constexpr uint32_t MindBits = mechanicBit(MECHANIC_CHARMED) | mechanicBit(MECHANIC_FLEEING) | mechanicBit(MECHANIC_ASLEEP)
        | mechanicBit(MECHANIC_DISORIENTED) | mechanicBit(MECHANIC_POLYMORPHED) | mechanicBit(MECHANIC_HORRIFIED);
    constexpr uint32_t ControlBits = StunBits | RootBits | SlowBits | MindBits;

    /// every item the bot carries: its backpack and its bags. `visit` returns false to end it
    template <typename Visitor>
    void forEachCarried(Player& bot, Visitor&& visit)
    {
        ItemInterface* items = bot.getItemInterface();
        if (items == nullptr)
            return;

        for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        {
            Item* item = items->GetInventoryItem(slot);
            if (item != nullptr && !visit(*item))
                return;
        }

        for (int16_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
        {
            Item* bag = items->GetInventoryItem(bagSlot);
            if (bag == nullptr || !bag->isContainer())
                continue;

            Container* container = static_cast<Container*>(bag);
            const uint32_t slots = container->getSlotCount();
            for (uint32_t slot = 0; slot < slots; ++slot)
            {
                Item* item = container->getItem(static_cast<int16_t>(slot));
                if (item != nullptr && !visit(*item))
                    return;
            }
        }
    }

    bool isLastingGain(uint32_t aura)
    {
        switch (aura)
        {
            case SPELL_AURA_MOD_STAT:
            case SPELL_AURA_MOD_RESISTANCE:
            case SPELL_AURA_MOD_ATTACK_POWER:
            case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
            case SPELL_AURA_MOD_DAMAGE_DONE:
            case SPELL_AURA_MOD_HEALING_DONE:
            case SPELL_AURA_MOD_INCREASE_HEALTH:
            case SPELL_AURA_MOD_INCREASE_HEALTH_2:
            case AuraModRating:
            case SPELL_AURA_MOD_POWER_REGEN:
            case SPELL_AURA_MOD_HEALTH_REGEN_DURING_COMBAT:
            case SPELL_AURA_MOD_CRIT_PERCENT:
                return true;
            default:
                return false;
        }
    }

    bool isOffense(uint32_t aura)
    {
        switch (aura)
        {
            case SPELL_AURA_MOD_ATTACK_POWER:
            case SPELL_AURA_MOD_ATTACK_POWER_PCT:
            case SPELL_AURA_MOD_RANGED_ATTACK_POWER:
            case SPELL_AURA_MOD_DAMAGE_DONE:
            case SPELL_AURA_MOD_DAMAGE_PERCENT_DONE:
            case SPELL_AURA_MOD_HEALING_DONE:
            case SPELL_AURA_MOD_CRIT_PERCENT:
            case SPELL_AURA_MOD_CASTING_SPEED:
            case SPELL_AURA_MOD_HASTE:
            case SPELL_AURA_MOD_RANGED_HASTE:
            case AuraModRating:
            case SPELL_AURA_MOD_STAT:
                return true;
            default:
                return false;
        }
    }

    bool isDefense(uint32_t aura, int32_t points)
    {
        switch (aura)
        {
            case SPELL_AURA_SCHOOL_ABSORB:
            case SPELL_AURA_MOD_RESISTANCE:
            case SPELL_AURA_MOD_RESISTANCE_PCT:
            case SPELL_AURA_MOD_DODGE_PERCENT:
            case SPELL_AURA_MOD_PARRY_PERCENT:
            case SPELL_AURA_MOD_INCREASE_HEALTH:
            case SPELL_AURA_MOD_INCREASE_HEALTH_2:
            case SPELL_AURA_MOD_INCREASE_HEALTH_PERCENT:
                return true;
            case SPELL_AURA_MOD_DAMAGE_PERCENT_TAKEN:
                return points < 0;
            default:
                return false;
        }
    }

    /// what holds the bot, as bits of mechanics
    uint32_t heldBy(Player& bot)
    {
        uint32_t held = 0;
        if (bot.hasAuraWithAuraEffect(SPELL_AURA_MOD_STUN))
            held |= StunBits;
        if (bot.hasAuraWithAuraEffect(SPELL_AURA_MOD_ROOT))
            held |= RootBits;
        if (bot.hasAuraWithAuraEffect(SPELL_AURA_MOD_FEAR))
            held |= mechanicBit(MECHANIC_FLEEING);
        if (bot.hasAuraWithAuraEffect(SPELL_AURA_MOD_CHARM))
            held |= mechanicBit(MECHANIC_CHARMED);
        if (bot.hasAuraWithAuraEffect(SPELL_AURA_MOD_CONFUSE))
            held |= mechanicBit(MECHANIC_POLYMORPHED) | mechanicBit(MECHANIC_DISORIENTED);
        if (bot.hasAuraWithMechanic(MECHANIC_ASLEEP))
            held |= mechanicBit(MECHANIC_ASLEEP);
        if (bot.hasAuraWithAuraEffect(SPELL_AURA_MOD_DECREASE_SPEED))
            held |= SlowBits;
        return held;
    }

    /// the creatures in the area that have turned to the bot
    void collectAttackers(Player& bot, std::vector<Creature*>& attackers)
    {
        attackers.clear();
        if (bot.getWorldMap() == nullptr)
            return;

        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), AttackerRange, attackers);
        std::erase_if(attackers, [&bot](Creature* creature)
        {
            return creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || !creature->isInCombat() || creature->getTargetGuid() != bot.getGuid();
        });
    }

    /// worth what has a long cooldown, and not about to end anyway
    bool isSerious(Player& bot, BotState const& state, Unit& victim)
    {
        if (victim.getHealthPct() < SeriousAbove)
            return false;

        if (victim.isPlayer() || state.enemyCount >= 2 || bot.getHealthPct() < HurtBelow || isBoss(victim))
            return true;

        if (!victim.isCreature())
            return false;

        CreatureProperties const* properties = static_cast<Creature&>(victim).GetCreatureProperties();
        return properties != nullptr && properties->Rank != 0;
    }
}

BotSurvival& BotSurvival::getInstance()
{
    static BotSurvival mInstance;
    return mInstance;
}

// What a spell is good for in a fight, by what its effects do.
SurvivalUse BotSurvival::classify(SpellInfo const& spell, uint32_t& breaks)
{
    breaks = 0;

    bool isHealth = false;
    bool isMana = false;
    bool isStun = false;
    bool isSilence = false;
    bool isDamage = false;
    bool isVanish = false;
    bool isRun = false;
    bool hasGain = false;
    bool hasOffense = false;
    bool hasDefense = false;
    bool hasOther = false;

    for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
    {
        const uint32_t effect = spell.getEffect(i);
        switch (effect)
        {
            case SPELL_EFFECT_NULL:
                continue;
            case SPELL_EFFECT_HEAL:
            case SPELL_EFFECT_HEAL_MAX_HEALTH:
            case RestoreHealthPercent:
                isHealth = true;
                continue;
            case SPELL_EFFECT_ENERGIZE:
            case RestorePowerPercent:
                isMana = isMana || spell.getEffectMiscValue(i) == static_cast<int32_t>(POWER_TYPE_MANA);
                continue;
            case SPELL_EFFECT_DISPEL_MECHANIC:
                breaks |= mechanicBit(static_cast<uint32_t>(spell.getEffectMiscValue(i)));
                continue;
            case SPELL_EFFECT_INTERRUPT_CAST:
                isSilence = true;
                continue;
            case SPELL_EFFECT_SCHOOL_DAMAGE:
                isDamage = true;
                continue;
            case SPELL_EFFECT_APPLY_AURA:
                break;
            case SPELL_EFFECT_DUMMY:
            case SPELL_EFFECT_SCRIPT_EFFECT:
            case SPELL_EFFECT_TRIGGER_SPELL:
                // (what it does stands in a script: the other effects tell)
                continue;
            default:
                hasOther = true;
                continue;
        }

        const uint32_t aura = spell.getEffectApplyAuraName(i);
        const int32_t points = spell.getEffectBasePoints(i) + 1;
        switch (aura)
        {
            case SPELL_AURA_MECHANIC_IMMUNITY:
                breaks |= mechanicBit(static_cast<uint32_t>(spell.getEffectMiscValue(i)));
                continue;
            case SPELL_AURA_MECHANIC_IMMUNITY_MASK:
                breaks |= static_cast<uint32_t>(spell.getEffectMiscValue(i));
                continue;
            case SPELL_AURA_PERIODIC_HEAL:
                isHealth = true;
                continue;
            case SPELL_AURA_MOD_STUN:
                isStun = true;
                continue;
            case SPELL_AURA_MOD_SILENCE:
                isSilence = true;
                continue;
            case SPELL_AURA_MOD_STEALTH:
                isVanish = true;
                continue;
            case SPELL_AURA_MOD_INCREASE_SPEED:
                isRun = true;
                continue;
            case SPELL_AURA_TRANSFORM:
            case SPELL_AURA_MOUNTED:
            case SPELL_AURA_MOD_INVISIBILITY:
            case SPELL_AURA_MOD_PACIFY:
            case SPELL_AURA_MOD_SHAPESHIFT:
                hasOther = true;
                continue;
            default:
                break;
        }

        hasGain = hasGain || (isLastingGain(aura) && points > 0);
        hasOffense = hasOffense || (isOffense(aura) && points > 0);
        hasDefense = hasDefense || isDefense(aura, points);
    }

    // a form, a mount, something it summons or opens: nothing for a fight
    if (hasOther)
        return SurvivalUse::None;

    if (isStun)
        return SurvivalUse::StunAround;
    if (isSilence)
        return SurvivalUse::Interrupt;
    if (isHealth)
        return SurvivalUse::Health;
    if (isMana)
        return SurvivalUse::Mana;
    if ((breaks & ControlBits) != 0)
        return SurvivalUse::BreakControl;
    if (isDamage)
        return SurvivalUse::Damage;
    if (isVanish)
        return SurvivalUse::Vanish;
    if (isRun)
        return SurvivalUse::Run;

    if (hasGain && spell.getSpellDefaultDuration(nullptr) >= BuffDuration)
        return SurvivalUse::Buff;
    if (hasOffense)
        return SurvivalUse::Offense;
    if (hasDefense)
        return SurvivalUse::Defense;

    return SurvivalUse::None;
}

void BotSurvival::build()
{
    if (m_isBuilt)
        return;

    std::array<size_t, 5> counts{};
    for (const auto& [entry, properties] : *sMySQLStore.getItemPropertiesStore())
    {
        const bool isTrinket = properties.InventoryType == INVTYPE_TRINKET;
        if (!isTrinket && (properties.Class != ITEM_CLASS_CONSUMABLE || properties.InventoryType != INVTYPE_NON_EQUIP))
            continue;

        for (uint8_t i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
        {
            ItemSpell const& itemSpell = properties.Spells[i];
            if (itemSpell.Id == 0 || itemSpell.Trigger != USE)
                continue;

            SpellInfo const* spell = sSpellMgr.getSpellInfo(itemSpell.Id);
            if (spell == nullptr)
                continue;

            // food and drink are for a rest (see BotFood), a bandage is for one who stands still
            if ((spell->getAuraInterruptFlags() & AURA_INTERRUPT_ON_STAND_UP) != 0 || spell->isChanneled() || (spell->getAttributes() & ATTRIBUTES_REQ_OOC) != 0)
                continue;

            UsableItem item;
            item.use = classify(*spell, item.breaks);
            item.entry = entry;
            item.spellId = itemSpell.Id;
            item.spellIndex = i;
            item.level = properties.RequiredLevel;
            item.isTrinket = isTrinket;
            item.isPotion = !isTrinket && properties.SubClass == ITEM_SUBCLASS_POTION;

            bool isWanted = false;
            switch (item.use)
            {
                case SurvivalUse::Health:
                case SurvivalUse::Mana:
                case SurvivalUse::BreakControl:
                    isWanted = true;
                    break;
                case SurvivalUse::Buff:
                    isWanted = !isTrinket;
                    break;
                case SurvivalUse::Offense:
                case SurvivalUse::Defense:
                    isWanted = isTrinket;
                    break;
                default:
                    break;
            }
            if (!isWanted)
                continue;

            for (uint8_t j = 0; j < MAX_SPELL_EFFECTS; ++j)
            {
                const uint32_t effect = spell->getEffect(j);
                if (effect == SPELL_EFFECT_HEAL || effect == SPELL_EFFECT_ENERGIZE)
                {
                    item.amount = static_cast<uint32_t>(std::max(spell->getEffectBasePoints(j) + 1, 0));
                    break;
                }

                if (effect == RestoreHealthPercent || effect == RestorePowerPercent)
                {
                    item.amount = static_cast<uint32_t>(std::max(spell->getEffectBasePoints(j) + 1, 0));
                    item.isPercent = true;
                    break;
                }
            }

            // a potion of a shop or of an alchemist, not one of a battleground, an instance or an event
            item.isPlain = !isTrinket && (item.use == SurvivalUse::Health || item.use == SurvivalUse::Mana) && item.amount != 0 && !item.isPercent
                && properties.Quality == 1 && properties.BuyPrice != 0 && properties.Bonding == 0 && !properties.HasFlag(ITEM_FLAG_CONJURED)
                && properties.RequiredSkill == 0 && properties.RequiredSpell == 0 && properties.RequiredFaction == 0 && properties.RequiredPlayerRank1 == 0
                && properties.MapID == 0 && properties.ZoneNameID == 0 && properties.MaxCount == 0;

            m_items[entry] = item;
            if (item.isPlain)
                m_plainPotions.push_back(item);

            if (item.isTrinket)
                ++counts[3];
            else if (item.use == SurvivalUse::Health)
                ++counts[0];
            else if (item.use == SurvivalUse::Mana)
                ++counts[1];
            else if (item.use == SurvivalUse::Buff)
                ++counts[2];
            else
                ++counts[4];
            break;
        }
    }

    // the same choice on every run: the highest level first, then the one that gives the most
    std::sort(m_plainPotions.begin(), m_plainPotions.end(), [](UsableItem const& left, UsableItem const& right)
    {
        if (left.level != right.level)
            return left.level > right.level;
        if (left.amount != right.amount)
            return left.amount > right.amount;
        return left.entry < right.entry;
    });

    m_isBuilt = true;
    sLogger.info("TestBots : survival: {} items that give health, {} that give mana, {} scrolls and elixirs, {} trinkets to use, {} that end a loss of control",
        counts[0], counts[1], counts[2], counts[3], counts[4]);
}

BotSurvival::UsableItem const* BotSurvival::find(Item& item) const
{
    const auto itr = m_items.find(item.getEntry());
    return itr != m_items.end() ? &itr->second : nullptr;
}

bool BotSurvival::mayUse(Player& bot, Item& item, UsableItem const& info) const
{
    ItemProperties const* properties = item.getItemProperties();
    if (properties == nullptr || info.level > bot.getLevel())
        return false;

    if (properties->AllowableClass > 0 && (properties->AllowableClass & static_cast<int64_t>(bot.getClassMask())) == 0)
        return false;

    if (properties->AllowableRace > 0 && (static_cast<uint64_t>(properties->AllowableRace) & bot.getRaceMask()) == 0)
        return false;

    if (properties->RequiredSkill != 0 && (!bot.hasSkillLine(properties->RequiredSkill) || bot.getSkillLineCurrent(properties->RequiredSkill) < properties->RequiredSkillRank))
        return false;

    if (properties->RequiredSpell != 0 && !bot.hasSpell(properties->RequiredSpell))
        return false;

    // (the core does not ask for these when a bot uses the item: it is not used)
    if (properties->RequiredFaction != 0)
        return false;

    if (properties->MapID != 0 && properties->MapID != bot.GetMapId())
        return false;

    return true;
}

// The way the core uses an item for a client: the spell of the item, cast by the player with
// the item as its caster.
bool BotSurvival::useItem(Player& bot, Item& item, UsableItem const& info) const
{
    SpellInfo const* spellInfo = sSpellMgr.getSpellInfo(info.spellId);
    if (spellInfo == nullptr || !bot.cooldownCanCast(item.getItemProperties(), info.spellIndex))
        return false;

    Spell* spell = sSpellMgr.newSpell(&bot, spellInfo, false, nullptr);
    if (spell == nullptr)
        return false;

    spell->setItemCaster(&item);

    SpellCastTargets targets(bot.getGuid());
    return spell->prepare(&targets) == SPELL_CAST_SUCCESS;
}

// The one that gives the most of what the bot may use now.
//
// In a fight the core leaves the cooldown of a potion to the client, it starts its own one
// when the fight is over. A bot has no client: it waits two minutes by itself, and from 3.x on
// until the fight has ended. A healthstone has its own cooldown.
bool BotSurvival::usePotion(Player& bot, SurvivalState& survival, SurvivalUse wanted)
{
    const uint32_t now = Util::getMSTime();
    const bool mayDrink = isReached(now, survival.nextPotionAt) && !(survival.hasDrunk && WoW::isServerExpansionAtLeast(WoW::Expansion::_WotLK));
    const uint64_t whole = wanted == SurvivalUse::Health ? bot.getMaxHealth() : bot.getMaxPower(POWER_TYPE_MANA);

    Item* best = nullptr;
    UsableItem const* bestInfo = nullptr;
    uint64_t bestAmount = 0;

    forEachCarried(bot, [&](Item& item)
    {
        UsableItem const* info = find(item);
        if (info == nullptr || info->isTrinket || info->use != wanted || (info->isPotion && !mayDrink) || !mayUse(bot, item, *info) || !bot.cooldownCanCast(item.getItemProperties(), info->spellIndex))
            return true;

        const uint64_t amount = info->isPercent ? whole * info->amount / 100 : info->amount;
        if (best == nullptr || amount > bestAmount)
        {
            best = &item;
            bestInfo = info;
            bestAmount = amount;
        }
        return true;
    });

    if (best == nullptr || !useItem(bot, *best, *bestInfo))
        return false;

    if (bestInfo->isPotion)
    {
        survival.nextPotionAt = stamp(now + PotionPause);
        survival.hasDrunk = true;
    }

    ++(wanted == SurvivalUse::Health ? m_healthItems : m_manaItems);
    return true;
}

// A scroll or an elixir from the bags whose effect the bot does not have yet.
bool BotSurvival::useBuff(Player& bot)
{
    Item* chosen = nullptr;
    UsableItem const* chosenInfo = nullptr;

    forEachCarried(bot, [&](Item& item)
    {
        UsableItem const* info = find(item);
        if (info == nullptr || info->use != SurvivalUse::Buff || bot.hasAurasWithId(info->spellId) || !mayUse(bot, item, *info)
            || !bot.cooldownCanCast(item.getItemProperties(), info->spellIndex))
            return true;

        // the strongest first: a weaker one of the same kind does not take its place afterwards
        if (chosen == nullptr || info->level > chosenInfo->level)
        {
            chosen = &item;
            chosenInfo = info;
        }
        return true;
    });

    if (chosen == nullptr || !useItem(bot, *chosen, *chosenInfo))
        return false;

    ++m_buffItems;
    return true;
}

bool BotSurvival::useTrinket(Player& bot, SurvivalUse wanted, uint32_t held)
{
    ItemInterface* items = bot.getItemInterface();
    if (!worldConfig.bots.survivalTrinkets || items == nullptr)
        return false;

    for (const int16_t slot : { static_cast<int16_t>(EQUIPMENT_SLOT_TRINKET1), static_cast<int16_t>(EQUIPMENT_SLOT_TRINKET2) })
    {
        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr)
            continue;

        UsableItem const* info = find(*item);
        if (info == nullptr || info->use != wanted || (wanted == SurvivalUse::BreakControl && (info->breaks & held) == 0) || !mayUse(bot, *item, *info))
            continue;

        if (useItem(bot, *item, *info))
        {
            ++m_trinkets;
            return true;
        }
    }

    return false;
}

// The abilities of its race: active spells the character knows, that belong to no class and
// that the list of skills gives to certain races only.
void BotSurvival::readRacials(Player& bot, SurvivalState& survival) const
{
    survival.racialLevel = bot.getLevel();
    survival.racials.clear();

    for (const uint32_t spellId : bot.getSpellSet())
    {
        SpellInfo const* spell = sSpellMgr.getSpellInfo(spellId);
        if (spell == nullptr || spell->isPassive() || spell->isChanneled() || spell->isProfession() || spell->getSpellFamilyName() != SPELLFAMILY_GENERIC)
            continue;

        if (std::max(spell->getRecoveryTime(), spell->getCategoryRecoveryTime()) < ShortRecovery)
            continue;

        bool isRacial = false;
        for (const auto& [id, ability] : sSpellMgr.getSkillEntryRangeForSpell(spellId))
            isRacial = isRacial || ability->race_mask != 0;
        if (!isRacial)
            continue;

        RacialSpell racial;
        racial.spell = spell;
        racial.use = classify(*spell, racial.breaks);
        if (racial.use == SurvivalUse::None || racial.use == SurvivalUse::Buff)
            continue;

        // what needs a victim has a range, what works around the bot has none
        racial.onSelf = racial.use != SurvivalUse::Damage
            && (racial.use == SurvivalUse::Interrupt || racial.use == SurvivalUse::StunAround ? spell->getMaxRange(false, &bot) <= 0.0f : true);
        survival.racials.push_back(racial);
    }
}

bool BotSurvival::useRacial(Player& bot, SurvivalState& survival, SurvivalUse wanted, Unit* victim, uint32_t held)
{
    if (!worldConfig.bots.survivalRacials)
        return false;

    for (RacialSpell const& racial : survival.racials)
    {
        if (racial.use != wanted || (wanted == SurvivalUse::BreakControl && (racial.breaks & held) == 0))
            continue;

        if (!racial.onSelf && victim == nullptr)
            continue;

        if (bot.castSpell(racial.onSelf ? &bot : victim, racial.spell, false) == SPELL_CAST_SUCCESS)
        {
            ++m_racials;
            return true;
        }
    }

    return false;
}

// Stunned, feared, rooted: the ability of its race first, then the trinket.
void BotSurvival::breakControl(Player& bot, SurvivalState& survival)
{
    uint32_t held = heldBy(bot);

    // a slow only matters to one that runs for its life
    if (survival.fleeUntil == 0)
        held &= ~SlowBits;

    if (held == 0)
        return;

    if (useRacial(bot, survival, SurvivalUse::BreakControl, nullptr, held))
    {
        ++m_breaks;
        return;
    }

    // the trinket is kept for what really takes the bot out of the fight
    if ((held & ~SlowBits) != 0 && useTrinket(bot, SurvivalUse::BreakControl, held & ~SlowBits))
        ++m_breaks;
}

void BotSurvival::useAbilities(Player& bot, BotState& state, Unit& victim)
{
    SurvivalState& survival = state.survival;
    const uint32_t now = Util::getMSTime();
    const bool serious = isSerious(bot, state, victim);
    const uint8_t healthPct = bot.getHealthPct();

    if (isReached(now, survival.trinketAt))
    {
        survival.trinketAt = stamp(now + TrinketLookTime);
        if (healthPct < worldConfig.bots.survivalRacialHealPercent && (useTrinket(bot, SurvivalUse::Health, 0) || useTrinket(bot, SurvivalUse::Defense, 0)))
            return;
        if (bot.getMaxPower(POWER_TYPE_MANA) != 0 && bot.getPowerPct(POWER_TYPE_MANA) < HurtBelow && useTrinket(bot, SurvivalUse::Mana, 0))
            return;
        if (serious && useTrinket(bot, SurvivalUse::Offense, 0))
            return;
    }

    if (worldConfig.bots.survivalBuffItems && isReached(now, survival.buffAt))
    {
        survival.buffAt = stamp(now + BuffLookTime);
        if (useBuff(bot))
            return;
    }

    if (survival.racials.empty() || !isReached(now, survival.racialAt))
        return;

    survival.racialAt = stamp(now + RacialLookTime);

    const float distance = bot.CalcDistance(&victim);
    if (victim.isCastingSpell() && distance <= CloseRange && useRacial(bot, survival, SurvivalUse::Interrupt, &victim, 0))
        return;

    if (healthPct < worldConfig.bots.survivalRacialHealPercent
        && (useRacial(bot, survival, SurvivalUse::Health, &victim, 0) || useRacial(bot, survival, SurvivalUse::Defense, &victim, 0)))
        return;

    // several enemies next to it
    if (healthPct < 70 && state.enemyCount >= 2 && distance <= CloseRange && useRacial(bot, survival, SurvivalUse::StunAround, &victim, 0))
        return;

    if (serious && (useRacial(bot, survival, SurvivalUse::Offense, &victim, 0) || useRacial(bot, survival, SurvivalUse::Damage, &victim, 0)))
        return;

    // Somebody else is there to take the enemy: one that is not the tank slips out of its sight
    // and lets go of it for a moment.
    if (state.tankGuid != 0 && state.combatRole != CombatRole::Tank && victim.getTargetGuid() == bot.getGuid() && healthPct < VanishBelow
        && useRacial(bot, survival, SurvivalUse::Vanish, &victim, 0))
    {
        bot.eventAttackStop();
        state.backOffGuid = victim.getGuid();
        state.backOffAt = now;
    }
}

bool BotSurvival::mayRun(Player& bot)
{
    WorldMap* map = bot.getWorldMap();
    if (bot.getGroup() != nullptr || map == nullptr || map->getBaseMap() == nullptr || !map->getBaseMap()->isWorldMap())
        return false;

    if (bot.isOnTaxi() || bot.isOnVehicle() || bot.GetTransport() != nullptr)
        return false;

    return !bot.hasUnitStateFlag(UNIT_STATE_ROOTED | UNIT_STATE_STUNNED | UNIT_STATE_CONFUSED | UNIT_STATE_FLEEING);
}

void BotSurvival::runFromUnreachable(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.survivalEnabled || !worldConfig.bots.survivalFlee || state.survival.fleeUntil != 0 || !mayRun(bot))
        return;

    const uint32_t now = Util::getMSTime();
    state.survival.fleeUntil = stamp(now + worldConfig.bots.survivalFleeSeconds * 1000);
    state.survival.fleeLimit = state.survival.fleeUntil;
    state.survival.fleeStepAt = 0;
    ++m_flees;
}

// Alone, in the open, hurt badly and the enemy far from dead: a player turns and runs. In a
// group the healer is the answer, and in a dungeon one that runs brings more.
bool BotSurvival::shouldFlee(Player& bot, BotState& state, Unit* victim) const
{
    if (!worldConfig.bots.survivalFlee || bot.getHealthPct() >= worldConfig.bots.survivalFleeHealthPercent || !isReached(Util::getMSTime(), state.survival.fleeAgainAt))
        return false;

    if (!mayRun(bot))
        return false;

    thread_local std::vector<Creature*> s_attackers;
    collectAttackers(bot, s_attackers);
    if (s_attackers.empty())
        return false;

    // one more hit wins it
    return victim == nullptr || s_attackers.size() > 1 || victim->getHealthPct() >= worldConfig.bots.survivalFleeEnemyPercent;
}

// The next piece of the way: away from who attacks, over ground it can walk, and where the
// fewest other creatures stand that would join in.
void BotSurvival::fleeOn(Player& bot, SurvivalState& survival) const
{
    const uint32_t now = Util::getMSTime();
    if (!isReached(now, survival.fleeStepAt) && !bot.movespline->Finalized())
        return;

    survival.fleeStepAt = stamp(now + FleeStepTime);

    const LocationVector own = bot.GetPosition();

    thread_local std::vector<Creature*> s_around;
    s_around.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(own, FleeStep + AttackerRange / 2.0f, s_around);

    // the nearest attacker, and everybody else who is an enemy and does not fight yet
    Creature* nearest = nullptr;
    float nearestDistance = 0.0f;
    std::erase_if(s_around, [&](Creature* creature)
    {
        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive())
            return true;

        if (creature->isInCombat() && creature->getTargetGuid() == bot.getGuid())
        {
            const float distance = bot.CalcDistance(creature);
            if (nearest == nullptr || distance < nearestDistance)
            {
                nearest = creature;
                nearestDistance = distance;
            }
            return true;
        }

        return !creature->isHostileTo(&bot);
    });

    const float away = nearest != nullptr ? std::atan2(own.y - nearest->GetPositionY(), own.x - nearest->GetPositionX()) : bot.GetOrientation();

    bool hasWay = false;
    size_t bestEnemies = 0;
    LocationVector best;
    for (const float turn : { 0.0f, 0.5f, -0.5f, 1.0f, -1.0f, 1.4f, -1.4f })
    {
        const float x = own.x + std::cos(away + turn) * FleeStep;
        const float y = own.y + std::sin(away + turn) * FleeStep;
        const float ground = bot.getMapHeight(LocationVector(x, y, own.z + 10.0f, 0.0f));
        if (ground < -5000.0f || std::fabs(ground - own.z) > FleeClimb)
            continue;

        const size_t enemies = static_cast<size_t>(std::count_if(s_around.begin(), s_around.end(), [x, y](Creature* creature)
        {
            const float dx = creature->GetPositionX() - x;
            const float dy = creature->GetPositionY() - y;
            return dx * dx + dy * dy < (AttackerRange / 2.0f) * (AttackerRange / 2.0f);
        }));

        if (!hasWay || enemies < bestEnemies)
        {
            hasWay = true;
            bestEnemies = enemies;
            best = LocationVector(x, y, ground, 0.0f);
        }

        if (bestEnemies == 0)
            break;
    }

    // no ground on any side: it turns round and fights
    if (!hasWay)
    {
        survival.fleeUntil = stamp(now);
        return;
    }

    if (!BotWalk::walkToward(bot, best, MoveIdFlee))
        survival.fleeUntil = stamp(now);
}

bool BotSurvival::step(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.survivalEnabled)
        return false;

    SurvivalState& survival = state.survival;
    const uint32_t now = Util::getMSTime();

    if (!bot.isInCombat() || !bot.isAlive())
    {
        survival.hasDrunk = false;
        if (survival.fleeUntil != 0)
        {
            survival.fleeUntil = 0;
            if (bot.isAlive())
                ++m_fleesSurvived;
        }
        return false;
    }

    if (survival.racialLevel != bot.getLevel())
        readRacials(bot, survival);

    if (worldConfig.bots.survivalBreakControl && isReached(now, survival.breakAt))
    {
        survival.breakAt = stamp(now + BreakLookTime);
        breakControl(bot, survival);
    }

    // (an item is used next to a cast of the bot only when that is over, as for a player)
    const bool casting = bot.isCastingSpell();
    if (!casting && isReached(now, survival.potionAt))
    {
        survival.potionAt = stamp(now + PotionLookTime);
        if (bot.getHealthPct() < worldConfig.bots.survivalHealthPotionPercent)
            usePotion(bot, survival, SurvivalUse::Health);
        else if (bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < worldConfig.bots.survivalManaPotionPercent)
            usePotion(bot, survival, SurvivalUse::Mana);
    }

    if (survival.fleeUntil != 0)
    {
        // nobody hits it: it runs on until they give up, to turn round now would be its death
        if (isReached(now, survival.fleeUntil) && !isReached(now, survival.fleeLimit) && bot.getHealth() >= survival.fleeHealth)
            survival.fleeUntil = stamp(now + FleeStepTime);

        if (!isReached(now, survival.fleeUntil) && !bot.hasUnitStateFlag(UNIT_STATE_ROOTED | UNIT_STATE_STUNNED))
        {
            fleeOn(bot, survival);
            return true;
        }

        // it has run long enough, or cannot move: it fights again
        survival.fleeUntil = 0;
    }

    Unit* victim = state.targetGuid != 0 ? bot.getWorldMapUnit(state.targetGuid) : nullptr;
    if (victim != nullptr && !victim->isAlive())
        victim = nullptr;

    if (shouldFlee(bot, state, victim))
    {
        survival.fleeUntil = stamp(now + worldConfig.bots.survivalFleeSeconds * 1000);
        survival.fleeLimit = stamp(now + worldConfig.bots.survivalFleeSeconds * 1000 * FleeLonger);
        survival.fleeHealth = bot.getHealth();
        survival.fleeAgainAt = stamp(now + worldConfig.bots.survivalFleePauseSeconds * 1000);
        survival.fleeStepAt = 0;
        ++m_flees;

        if (casting)
            bot.interruptSpell();
        bot.eventAttackStop();
        state.targetGuid = 0;
        bot.setTargetGuid(0);

        useRacial(bot, survival, SurvivalUse::Run, nullptr, 0);
        fleeOn(bot, survival);
        return true;
    }

    if (victim != nullptr && !casting)
        useAbilities(bot, state, *victim);

    return false;
}

void BotSurvival::giveStartItems(Player& bot)
{
    const uint32_t wanted = worldConfig.bots.survivalStartPotions;
    if (!m_isBuilt || !worldConfig.bots.survivalEnabled || wanted == 0)
        return;

    // once per bot and server run
    {
        std::lock_guard<std::mutex> guard(m_startMutex);
        if (!m_startGiven.insert(bot.getGuidLow()).second)
            return;
    }

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return;

    for (const SurvivalUse use : { SurvivalUse::Health, SurvivalUse::Mana })
    {
        if (use == SurvivalUse::Mana && bot.getMaxPower(POWER_TYPE_MANA) == 0)
            continue;

        // (one that has some left keeps those)
        bool hasSome = false;
        forEachCarried(bot, [&](Item& item)
        {
            UsableItem const* info = find(item);
            hasSome = info != nullptr && !info->isTrinket && info->use == use && mayUse(bot, item, *info);
            return !hasSome;
        });
        if (hasSome)
            continue;

        for (UsableItem const& potion : m_plainPotions)
        {
            if (potion.use != use || potion.level > bot.getLevel())
                continue;

            items->AddItemById(potion.entry, wanted, 0);
            break;
        }
    }
}

bool BotSurvival::keepsItem(Player& bot, Item& item, uint32_t& kept) const
{
    if (!m_isBuilt || !worldConfig.bots.survivalEnabled || kept >= worldConfig.bots.survivalKeepStacks)
        return false;

    UsableItem const* info = find(item);
    if (info == nullptr || info->isTrinket || !mayUse(bot, item, *info))
        return false;

    if (info->use == SurvivalUse::Mana && bot.getMaxPower(POWER_TYPE_MANA) == 0)
        return false;

    ++kept;
    return true;
}

SurvivalTotals BotSurvival::getTotals() const
{
    SurvivalTotals totals;
    totals.healthItems = m_healthItems.load();
    totals.manaItems = m_manaItems.load();
    totals.buffItems = m_buffItems.load();
    totals.trinkets = m_trinkets.load();
    totals.racials = m_racials.load();
    totals.breaks = m_breaks.load();
    totals.flees = m_flees.load();
    totals.fleesSurvived = m_fleesSurvived.load();
    return totals;
}
