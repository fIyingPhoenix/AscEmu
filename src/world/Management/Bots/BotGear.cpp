/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotGear.hpp"

#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/Loot/LootDefines.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>

using namespace Bots;

namespace
{
    // the ways a bot fights, as far as its equipment goes
    enum class Build : uint8_t
    {
        StrengthMelee,
        AgilityMelee,
        AgilityRanged,
        ShieldTank,
        AgilityTank,
        Caster,
        Healer,
        Count
    };

    // what one point of a stat is worth
    struct Weights
    {
        float strength;
        float agility;
        float stamina;
        float intellect;
        float spirit;
        float attackPower;
        float spellPower;
        float healingPower;     // spell power that only heals (older items)
        float hit;
        float crit;
        float haste;
        float expertise;
        float armorPenetration;
        float defense;          // defense, dodge, parry and block
        float manaRegeneration;
        float armor;
        float meleeDps;         // damage per second of the weapon in the main hand
        float rangedDps;
    };

    constexpr Weights BuildWeights[static_cast<size_t>(Build::Count)] =
    {
        //  str    agi    sta    int    spi    ap     sp     heal   hit    crit   haste  exp    arp    def    mp5    armor   melee  ranged
        {   1.0f,  0.5f,  0.4f,  0.0f,  0.0f,  0.5f,  0.0f,  0.0f,  0.8f,  0.7f,  0.5f,  0.8f,  0.6f,  0.0f,  0.0f,  0.01f,  4.0f,  0.0f },   // StrengthMelee
        {   0.4f,  1.0f,  0.4f,  0.0f,  0.0f,  0.5f,  0.0f,  0.0f,  0.8f,  0.7f,  0.6f,  0.8f,  0.6f,  0.0f,  0.0f,  0.01f,  4.0f,  0.0f },   // AgilityMelee
        {   0.0f,  1.0f,  0.4f,  0.15f, 0.0f,  0.5f,  0.0f,  0.0f,  0.8f,  0.7f,  0.5f,  0.0f,  0.6f,  0.0f,  0.0f,  0.01f,  0.4f,  4.0f },   // AgilityRanged
        {   0.6f,  0.3f,  1.0f,  0.0f,  0.0f,  0.2f,  0.0f,  0.0f,  0.4f,  0.2f,  0.1f,  0.6f,  0.1f,  0.8f,  0.0f,  0.05f,  2.0f,  0.0f },   // ShieldTank
        {   0.3f,  1.0f,  1.0f,  0.0f,  0.0f,  0.3f,  0.0f,  0.0f,  0.4f,  0.3f,  0.2f,  0.6f,  0.1f,  0.5f,  0.0f,  0.05f,  0.5f,  0.0f },   // AgilityTank
        {   0.0f,  0.0f,  0.4f,  1.0f,  0.3f,  0.0f,  1.0f,  0.3f,  0.8f,  0.7f,  0.7f,  0.0f,  0.0f,  0.0f,  0.8f,  0.005f, 0.0f,  0.0f },   // Caster
        {   0.0f,  0.0f,  0.4f,  1.0f,  0.7f,  0.0f,  1.0f,  0.55f, 0.0f,  0.5f,  0.7f,  0.0f,  0.0f,  0.0f,  1.2f,  0.005f, 0.0f,  0.0f },   // Healer
    };

    // armor of a lighter kind than the bot may wear is worth this part of its score
    constexpr float LighterArmorFactor = 0.75f;
    // a weapon in the off hand hits for half
    constexpr float OffHandDpsFactor = 0.5f;
    // what one item level is worth: it only decides between two items of the same worth
    constexpr float ItemLevelWeight = 0.01f;
    // an item has to be better by this much, so that two equal items do not change places
    constexpr float MinimumGain = 0.001f;

    // the kinds of armor from cloth to plate, as bits of the armor proficiency and as item sub class
    constexpr uint32_t LightestArmor = ITEM_SUBCLASS_ARMOR_CLOTH;
    constexpr uint32_t HeaviestArmor = ITEM_SUBCLASS_ARMOR_PLATE_MAIL;
    constexpr uint32_t FishingPole = ITEM_SUBCLASS_WEAPON_FISHING_POLE;

    Build buildOfClass(uint8_t classId, CombatRole role)
    {
        switch (classId)
        {
            case WARRIOR:
            case DEATHKNIGHT:
                // a death knight tanks with a two-handed weapon, see makeWearer
                return role == CombatRole::Tank ? Build::ShieldTank : Build::StrengthMelee;
            case PALADIN:
                if (role == CombatRole::Tank)
                    return Build::ShieldTank;
                return role == CombatRole::Healer ? Build::Healer : Build::StrengthMelee;
            case HUNTER:
                return Build::AgilityRanged;
            case ROGUE:
                return Build::AgilityMelee;
            case DEMONHUNTER:
                return role == CombatRole::Tank ? Build::AgilityTank : Build::AgilityMelee;
            case MONK:
                if (role == CombatRole::Tank)
                    return Build::AgilityTank;
                return role == CombatRole::Healer ? Build::Healer : Build::AgilityMelee;
            case DRUID:
                if (role == CombatRole::Tank)
                    return Build::AgilityTank;
                return role == CombatRole::Healer ? Build::Healer : Build::Caster;
            case PRIEST:
            case SHAMAN:
            case EVOKER:
                return role == CombatRole::Healer ? Build::Healer : Build::Caster;
            case MAGE:
            case WARLOCK:
            default:
                return Build::Caster;
        }
    }

    Build buildOf(Player const& bot, CombatRole role)
    {
        return buildOfClass(bot.getClass(), role);
    }

    float weaponDps(ItemProperties const& properties)
    {
        if (properties.Delay == 0)
            return 0.0f;

        float damage = 0.0f;
        for (const ItemDamage& part : properties.Damage)
            damage += (part.Min + part.Max) * 0.5f;

        return damage * 1000.0f / static_cast<float>(properties.Delay);
    }

    float statWeight(Weights const& weights, uint8_t classId, uint32_t statType)
    {
        const bool physical = weights.attackPower > 0.0f;
        const bool magical = weights.spellPower > 0.0f;

        switch (statType)
        {
            case ITEM_MOD_MANA:
                return magical ? 0.05f : 0.0f;
            case ITEM_MOD_HEALTH:
                return weights.stamina * 0.1f;
            case ITEM_MOD_AGILITY:
                return weights.agility;
            case ITEM_MOD_STRENGTH:
                return weights.strength;
            case ITEM_MOD_INTELLECT:
                return weights.intellect;
            case ITEM_MOD_SPIRIT:
                return weights.spirit;
            case ITEM_MOD_STAMINA:
                return weights.stamina;
            case ITEM_MOD_DEFENSE_RATING:
            case ITEM_MOD_DODGE_RATING:
            case ITEM_MOD_PARRY_RATING:
            case ITEM_MOD_SHIELD_BLOCK_RATING:
                return weights.defense;
            case ITEM_MOD_BLOCK_VALUE:
                return weights.defense * 0.3f;
            case ITEM_MOD_MELEE_HIT_RATING:
            case ITEM_MOD_RANGED_HIT_RATING:
                return physical ? weights.hit : 0.0f;
            case ITEM_MOD_SPELL_HIT_RATING:
                return magical ? weights.hit : 0.0f;
            case ITEM_MOD_HIT_RATING:
                return weights.hit;
            case ITEM_MOD_MELEE_CRITICAL_STRIKE_RATING:
            case ITEM_MOD_RANGED_CRITICAL_STRIKE_RATING:
                return physical ? weights.crit : 0.0f;
            case ITEM_MOD_SPELL_CRITICAL_STRIKE_RATING:
                return magical ? weights.crit : 0.0f;
            case ITEM_MOD_CRITICAL_STRIKE_RATING:
                return weights.crit;
            case ITEM_MOD_MELEE_HASTE_RATING:
            case ITEM_MOD_RANGED_HASTE_RATING:
                return physical ? weights.haste : 0.0f;
            case ITEM_MOD_SPELL_HASTE_RATING:
                return magical ? weights.haste : 0.0f;
            case ITEM_MOD_HASTE_RATING:
                return weights.haste;
            case ITEM_MOD_EXPERTISE_RATING:
                return weights.expertise;
            case ITEM_MOD_ATTACK_POWER:
                return weights.attackPower;
            case ITEM_MOD_RANGED_ATTACK_POWER:
                return weights.rangedDps > 0.0f ? weights.attackPower : 0.0f;
            case ITEM_MOD_FERAL_ATTACK_POWER:
                // only the animal forms of a druid have it
                return classId == DRUID ? weights.attackPower : 0.0f;
            case ITEM_MOD_SPELL_HEALING_DONE:
                // the numbers on healing items are about twice those on damage items
                return weights.healingPower;
            case ITEM_MOD_SPELL_DAMAGE_DONE:
            case ITEM_MOD_SPELL_POWER:
                return weights.spellPower;
            case ITEM_MOD_MANA_REGENERATION:
                return weights.manaRegeneration;
            case ITEM_MOD_ARMOR_PENETRATION_RATING:
                return weights.armorPenetration;
            case ITEM_MOD_HEALTH_REGEN:
                return weights.stamina * 0.2f;
            case ITEM_MOD_SPELL_PENETRATION:
                return magical ? 0.3f : 0.0f;
            case ITEM_MOD_MASTERY_RATING:
                return 0.6f;
            case ITEM_MOD_EXTRA_ARMOR:
                return weights.armor;
            default:
                return 0.0f;
        }
    }

    bool isBodyArmor(ItemProperties const& properties)
    {
        if (properties.Class != ITEM_CLASS_ARMOR)
            return false;

        const uint32_t subClass = properties.SubClass;
        if (subClass < LightestArmor || subClass > HeaviestArmor)
            return false;

        switch (properties.InventoryType)
        {
            case INVTYPE_HEAD:
            case INVTYPE_SHOULDERS:
            case INVTYPE_CHEST:
            case INVTYPE_ROBE:
            case INVTYPE_WAIST:
            case INVTYPE_LEGS:
            case INVTYPE_FEET:
            case INVTYPE_WRISTS:
            case INVTYPE_HANDS:
                return true;
            default:
                return false;
        }
    }

    // the heaviest kind of armor the bot has learned to wear at its level
    uint32_t heaviestArmorOf(Player const& bot)
    {
        const uint32_t proficiency = bot.getArmorProficiency();
        for (uint32_t subClass = HeaviestArmor; subClass > LightestArmor; --subClass)
        {
            if ((proficiency & (1u << subClass)) != 0)
                return subClass;
        }

        return LightestArmor;
    }

    struct Wearer
    {
        Player& bot;
        ItemInterface& items;
        Weights const& weights;
        uint8_t classId;
        uint32_t bestArmor;     // the heaviest kind of armor it may wear
        bool hasShield;         // tanks with a shield: no two-handed weapon
        bool countItemLevel;
    };

    Wearer makeWearer(Player& bot, ItemInterface& items, CombatRole role, bool countItemLevel)
    {
        const Build build = buildOf(bot, role);
        const uint8_t classId = bot.getClass();

        return Wearer{ bot, items, BuildWeights[static_cast<size_t>(build)], classId, heaviestArmorOf(bot),
            build == Build::ShieldTank && classId != DEATHKNIGHT, countItemLevel };
    }

    float scoreFor(Weights const& weights, uint8_t classId, uint32_t bestArmor, bool hasShield, bool countItemLevel, ItemProperties const& properties, int8_t slot);

    // What the item is worth to the bot in that slot, 0: it has no use for it. Whether the bot
    // may wear it is not looked at here.
    float scoreItem(Wearer const& wearer, ItemProperties const& properties, int8_t slot)
    {
        return scoreFor(wearer.weights, wearer.classId, wearer.bestArmor, wearer.hasShield, wearer.countItemLevel, properties, slot);
    }

    // the same without a character: all that counts of it is given
    float scoreFor(Weights const& weights, uint8_t classId, uint32_t bestArmor, bool hasShield, bool countItemLevel, ItemProperties const& properties, int8_t slot)
    {
        const uint32_t subClass = properties.SubClass;

        if (properties.Class == ITEM_CLASS_WEAPON)
        {
            // nothing to fight with
            if (subClass == FishingPole)
                return 0.0f;

            if (hasShield && properties.InventoryType == INVTYPE_2HWEAPON)
                return 0.0f;

            // who shoots does not throw
            if (weights.rangedDps > 0.0f && properties.InventoryType == INVTYPE_THROWN)
                return 0.0f;
        }

        float score = 0.0f;
        for (const auto& [statType, value] : properties.generalStatsMap)
            score += statWeight(weights, classId, statType) * static_cast<float>(value);

        score += static_cast<float>(properties.Armor) * weights.armor;

        if (properties.Class == ITEM_CLASS_WEAPON)
        {
            const float dps = weaponDps(properties);
            if (slot == EQUIPMENT_SLOT_MAINHAND)
            {
                // the hard hits of a slow weapon count for more than its damage per second says
                const float seconds = std::clamp(static_cast<float>(properties.Delay) / 1000.0f, 1.5f, 3.8f);
                score += dps * weights.meleeDps * (0.85f + 0.05f * seconds);
            }
            else if (slot == EQUIPMENT_SLOT_OFFHAND)
            {
                score += dps * weights.meleeDps * OffHandDpsFactor;
            }
            else if (slot == EQUIPMENT_SLOT_RANGED)
            {
                score += dps * weights.rangedDps;
            }
        }

        if (score < 0.0f)
            score = 0.0f;

        if (isBodyArmor(properties) && subClass < bestArmor)
            score *= LighterArmorFactor;

        if (countItemLevel)
            score += static_cast<float>(properties.ItemLevel) * ItemLevelWeight;

        return score;
    }

    float scoreWorn(Wearer const& wearer, int8_t slot)
    {
        Item* worn = wearer.items.GetInventoryItem(slot);
        if (worn == nullptr || worn->getItemProperties() == nullptr)
            return 0.0f;

        return scoreItem(wearer, *worn->getItemProperties(), slot);
    }

    bool isTwoHander(Item const* item)
    {
        return item != nullptr && item->getItemProperties() != nullptr && item->getItemProperties()->InventoryType == INVTYPE_2HWEAPON;
    }

    /// the set an item belongs to, 0: none
    uint32_t setOf(Item const* item)
    {
        ItemProperties const* properties = item != nullptr ? item->getItemProperties() : nullptr;
        if (properties == nullptr || properties->ItemSet == 0)
            return 0;

        return static_cast<uint32_t>(properties->ItemSet > 0 ? properties->ItemSet : sMySQLStore.getItemSetLinkedBonus(properties->ItemSet));
    }

    // The item in the slot is one of just as many pieces as a bonus of its set asks for: without
    // it the bonus is gone. Not when the new item is of the same set.
    bool holdsSetBonus(Wearer const& wearer, int8_t slot, ItemProperties const& replacement)
    {
        const uint32_t setId = setOf(wearer.items.GetInventoryItem(slot));
        if (setId == 0 || replacement.ItemSet == wearer.items.GetInventoryItem(slot)->getItemProperties()->ItemSet)
            return false;

        const auto* itemSet = sItemSetStore.lookupEntry(setId);
        if (itemSet == nullptr)
            return false;

        uint32_t pieces = 0;
        for (int16_t other = EQUIPMENT_SLOT_START; other < EQUIPMENT_SLOT_END; ++other)
        {
            if (setOf(wearer.items.GetInventoryItem(other)) == setId)
                ++pieces;
        }

        for (size_t i = 0; i < itemSet->spellId.size(); ++i)
        {
            if (itemSet->spellId[i] != 0 && itemSet->itemsCount[i] == pieces)
                return true;
        }

        return false;
    }

    // where an item would go and what the bot wins by it
    struct Placement
    {
        int8_t slot = ITEM_NO_SLOT_AVAILABLE;
        float gain = 0.0f;
        bool clearsOffHand = false;     // a two-handed weapon: what is in the off hand goes to the backpack first
    };

    void considerSlot(Wearer const& wearer, ItemProperties const& properties, int8_t slot, Placement& best)
    {
        const uint32_t type = properties.InventoryType;
        Item* mainHand = wearer.items.GetInventoryItem(EQUIPMENT_SLOT_MAINHAND);
        bool clearsOffHand = false;
        float worn = scoreWorn(wearer, slot);

        if (slot == EQUIPMENT_SLOT_OFFHAND)
        {
            // both hands are full, and the off hand alone is never armed
            if (isTwoHander(mainHand))
                return;

            if (mainHand == nullptr && properties.Class == ITEM_CLASS_WEAPON)
                return;
        }
        else if (slot == EQUIPMENT_SLOT_MAINHAND && type == INVTYPE_2HWEAPON)
        {
            // it takes the place of both hands
            if (wearer.items.GetInventoryItem(EQUIPMENT_SLOT_OFFHAND) != nullptr)
            {
                worn += scoreWorn(wearer, EQUIPMENT_SLOT_OFFHAND);
                clearsOffHand = true;
            }
        }
        else if (slot == EQUIPMENT_SLOT_RANGED)
        {
            // the ammunition the bot carries fits the weapon it has
            Item* ranged = wearer.items.GetInventoryItem(EQUIPMENT_SLOT_RANGED);
            if (ranged != nullptr && ranged->getItemProperties() != nullptr && ranged->getItemProperties()->AmmoType != properties.AmmoType)
                return;
        }

        const float score = scoreItem(wearer, properties, slot);
        if (score <= 0.0f)
            return;

        const float gain = score - worn;
        if (gain < MinimumGain || gain <= best.gain)
            return;

        // two items of about the same worth are not changed to and fro, and a bonus of a set is
        // only given up for something much better
        const bool breaksSet = holdsSetBonus(wearer, slot, properties) || (clearsOffHand && holdsSetBonus(wearer, EQUIPMENT_SLOT_OFFHAND, properties));
        const uint32_t percent = std::max(worldConfig.bots.gearMinGainPercent, breaksSet ? worldConfig.bots.gearSetKeepPercent : 0u);
        if (gain < worn * static_cast<float>(percent) / 100.0f)
            return;

        // the rules of the core for that slot: class, race, level, proficiency, skill, reputation, unique
        if (wearer.items.CanEquipItemInSlot(INVENTORY_SLOT_NOT_SET, slot, &properties, true, true) != 0)
            return;

        best.slot = slot;
        best.gain = gain;
        best.clearsOffHand = clearsOffHand;
    }

    Placement findPlacement(Wearer const& wearer, ItemProperties const& properties)
    {
        Placement best;

        if (properties.Class != ITEM_CLASS_WEAPON && properties.Class != ITEM_CLASS_ARMOR)
            return best;

        switch (properties.InventoryType)
        {
            case INVTYPE_HEAD:
            case INVTYPE_NECK:
            case INVTYPE_SHOULDERS:
            case INVTYPE_CHEST:
            case INVTYPE_ROBE:
            case INVTYPE_WAIST:
            case INVTYPE_LEGS:
            case INVTYPE_FEET:
            case INVTYPE_WRISTS:
            case INVTYPE_HANDS:
            case INVTYPE_CLOAK:
            {
                const int8_t slot = wearer.items.GetItemSlotByType(properties.InventoryType);
                if (slot >= 0 && slot < EQUIPMENT_SLOT_END)
                    considerSlot(wearer, properties, slot, best);
                break;
            }
            case INVTYPE_FINGER:
                considerSlot(wearer, properties, EQUIPMENT_SLOT_FINGER1, best);
                considerSlot(wearer, properties, EQUIPMENT_SLOT_FINGER2, best);
                break;
            case INVTYPE_TRINKET:
                considerSlot(wearer, properties, EQUIPMENT_SLOT_TRINKET1, best);
                considerSlot(wearer, properties, EQUIPMENT_SLOT_TRINKET2, best);
                break;
            case INVTYPE_WEAPON:
                considerSlot(wearer, properties, EQUIPMENT_SLOT_MAINHAND, best);
                if (wearer.bot.canDualWield())
                    considerSlot(wearer, properties, EQUIPMENT_SLOT_OFFHAND, best);
                break;
            case INVTYPE_2HWEAPON:
            case INVTYPE_WEAPONMAINHAND:
                considerSlot(wearer, properties, EQUIPMENT_SLOT_MAINHAND, best);
                break;
            case INVTYPE_WEAPONOFFHAND:
                if (wearer.bot.canDualWield())
                    considerSlot(wearer, properties, EQUIPMENT_SLOT_OFFHAND, best);
                break;
            case INVTYPE_SHIELD:
            case INVTYPE_HOLDABLE:
                considerSlot(wearer, properties, EQUIPMENT_SLOT_OFFHAND, best);
                break;
            case INVTYPE_RANGED:
            case INVTYPE_RANGEDRIGHT:
            case INVTYPE_THROWN:
            case INVTYPE_RELIC:
                considerSlot(wearer, properties, EQUIPMENT_SLOT_RANGED, best);
                break;
            default:
                // shirts, tabards, bags, ammunition and tools make nobody stronger
                break;
        }

        return best;
    }

    int8_t freeBackpackSlot(ItemInterface& items)
    {
        for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        {
            if (items.GetInventoryItem(slot) == nullptr)
                return static_cast<int8_t>(slot);
        }

        return ITEM_NO_SLOT_AVAILABLE;
    }

    // What the client asks for when an item is dragged from the backpack onto a slot of the
    // character: the same checks, then the same swap. The swap binds the item, takes the stats
    // of the old one away, gives those of the new one and shows it to who stands around.
    bool putOn(ItemInterface& items, int8_t backpackSlot, Item& item, Placement const& placement)
    {
        if (placement.clearsOffHand)
        {
            // first see that the weapon may go into the main hand at all, then empty the off hand
            if (items.CanEquipItemInSlot2(INVENTORY_SLOT_NOT_SET, placement.slot, &item, false, true) != 0)
                return false;

            const int8_t freeSlot = freeBackpackSlot(items);
            if (freeSlot == ITEM_NO_SLOT_AVAILABLE)
                return false;

            items.SwapItemSlots(EQUIPMENT_SLOT_OFFHAND, freeSlot);
        }

        if (items.CanEquipItemInSlot2(INVENTORY_SLOT_NOT_SET, placement.slot, &item, false, false) != 0)
            return false;

        if (Item* worn = items.GetInventoryItem(placement.slot))
        {
            if (items.CanEquipItemInSlot2(INVENTORY_SLOT_NOT_SET, backpackSlot, worn, false, false) != 0)
                return false;
        }

        items.SwapItemSlots(backpackSlot, placement.slot);
        return items.GetInventoryItem(placement.slot) == &item;
    }
}

float Bots::gearScore(uint8_t classId, CombatRole role, uint32_t heaviestArmor, ItemProperties const& properties, int8_t slot)
{
    if (properties.Class != ITEM_CLASS_WEAPON && properties.Class != ITEM_CLASS_ARMOR)
        return 0.0f;

    const Build build = buildOfClass(classId, role);
    return scoreFor(BuildWeights[static_cast<size_t>(build)], classId, heaviestArmor, build == Build::ShieldTank && classId != DEATHKNIGHT, true, properties, slot);
}

bool Bots::isGearUpgrade(Player& bot, CombatRole role, ItemProperties const& properties)
{
    if (properties.InventoryType == INVTYPE_NON_EQUIP)
        return false;

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return false;

    const Wearer wearer = makeWearer(bot, *items, role, true);

    return findPlacement(wearer, properties).slot != ITEM_NO_SLOT_AVAILABLE;
}

uint32_t Bots::upgradeGear(Player& bot, CombatRole role)
{
    // the core lets nobody change armor in a fight
    if (!bot.isAlive() || bot.isInCombat())
        return 0;

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return 0;

    const Wearer wearer = makeWearer(bot, *items, role, true);

    // what is better and lies in another bag comes into the backpack first
    for (int16_t bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Item const* bag = items->GetInventoryItem(bagSlot);
        if (bag == nullptr || !bag->isContainer() || bag->getItemProperties() == nullptr)
            continue;

        for (uint32_t i = 0; i < bag->getItemProperties()->ContainerSlots; ++i)
        {
            const auto slot = static_cast<int16_t>(i);
            Item const* item = items->GetInventoryItem(bagSlot, slot);
            ItemProperties const* properties = item != nullptr ? item->getItemProperties() : nullptr;
            if (properties == nullptr || properties->InventoryType == INVTYPE_NON_EQUIP || findPlacement(wearer, *properties).slot == ITEM_NO_SLOT_AVAILABLE)
                continue;

            const int8_t freeSlot = freeBackpackSlot(*items);
            if (freeSlot == ITEM_NO_SLOT_AVAILABLE)
                break;

            if (auto moved = items->SafeRemoveAndRetreiveItemFromSlot(bagSlot, slot, false))
                items->SafeAddItem(std::move(moved), INVENTORY_SLOT_NOT_SET, freeSlot);
        }
    }

    uint32_t changed = 0;
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr)
            continue;

        ItemProperties const* properties = item->getItemProperties();
        if (properties == nullptr || properties->InventoryType == INVTYPE_NON_EQUIP)
            continue;

        const Placement placement = findPlacement(wearer, *properties);
        if (placement.slot == ITEM_NO_SLOT_AVAILABLE)
            continue;

        // what was worn lies in this slot of the backpack now; the next look decides about it
        if (putOn(*items, static_cast<int8_t>(slot), *item, placement))
            ++changed;
    }

    return changed;
}

uint8_t Bots::lootRollChoice(Player& bot, CombatRole role, ItemProperties const& properties, bool needOnUpgrades)
{
    if (!needOnUpgrades || properties.InventoryType == INVTYPE_NON_EQUIP)
        return ROLL_GREED;

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return ROLL_GREED;

    // need is for what makes the bot stronger: a higher item level alone is no reason
    const Wearer wearer = makeWearer(bot, *items, role, false);

    return findPlacement(wearer, properties).slot != ITEM_NO_SLOT_AVAILABLE ? ROLL_NEED : ROLL_GREED;
}
