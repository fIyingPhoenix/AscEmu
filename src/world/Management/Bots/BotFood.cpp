/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotFood.hpp"
#include "BotMgr.hpp"

#include "Logging/Logger.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Container.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Creatures/CreatureDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Spell/Definitions/AuraEffects.hpp"
#include "Spell/Definitions/AuraInterruptFlags.hpp"
#include "Spell/Definitions/PowerType.hpp"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellCastTargets.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>

using namespace Bots;

namespace
{
    constexpr uint8_t KindFood = 1;
    constexpr uint8_t KindDrink = 2;

    constexpr uint32_t StockLookTime = 30000;       // ms between two counts of what a bot carries
    constexpr uint32_t ShopPause = 1800000;         // ms a bot that found nothing to buy does not go shopping again
    constexpr uint32_t ConjureLookTime = 20000;     // ms between two looks of a mage at what it has
    constexpr float VendorRange = 80.0f;            // yards around a bot in a town in which it buys
    constexpr uint32_t SpendPercent = 50;           // of its money a bot spends on one kind at most

    // wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    uint32_t stamp(uint32_t time)
    {
        return std::max<uint32_t>(time, 1);
    }

    bool usesMana(Player& bot)
    {
        return bot.getMaxPower(POWER_TYPE_MANA) != 0;
    }

    // every item the bot carries: its backpack and its bags
    template <typename Visitor>
    void forEachCarried(Player& bot, Visitor&& visit)
    {
        ItemInterface* items = bot.getItemInterface();
        if (items == nullptr)
            return;

        for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        {
            if (Item* item = items->GetInventoryItem(slot))
                visit(*item);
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
                if (Item* item = container->getItem(static_cast<int16_t>(slot)))
                    visit(*item);
            }
        }
    }
}

BotFood& BotFood::getInstance()
{
    static BotFood mInstance;
    return mInstance;
}

void BotFood::build()
{
    if (m_isBuilt)
        return;

    // Food and drink by what their spell does: it ends when its target stands up, and it
    // raises the regeneration of health (food) or of mana (drink), or gives them in steps.
    const auto classify = [](SpellInfo const& spell, bool& food, bool& drink)
    {
        food = false;
        drink = false;
        if ((spell.getAuraInterruptFlags() & AURA_INTERRUPT_ON_STAND_UP) == 0)
            return;

        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            const uint32_t aura = spell.getEffectApplyAuraName(i);
            if (aura == static_cast<uint32_t>(SPELL_AURA_MOD_HEALTH_REGEN) || aura == static_cast<uint32_t>(SPELL_AURA_PERIODIC_HEAL))
                food = true;
            else if ((aura == static_cast<uint32_t>(SPELL_AURA_MOD_POWER_REGEN) || aura == static_cast<uint32_t>(SPELL_AURA_PERIODIC_ENERGIZE)) && spell.getEffectMiscValue(i) == static_cast<int32_t>(POWER_TYPE_MANA))
                drink = true;
        }
    };

    for (const auto& [entry, properties] : *sMySQLStore.getItemPropertiesStore())
    {
        if (properties.Class != ITEM_CLASS_CONSUMABLE || properties.RequiredSkill != 0 || properties.RequiredSpell != 0 || properties.RequiredFaction != 0)
            continue;

        for (uint32_t i = 0; i < MAX_ITEM_PROTO_SPELLS; ++i)
        {
            ItemSpell const& itemSpell = properties.Spells[i];
            if (itemSpell.Id == 0 || itemSpell.Trigger != USE)
                continue;

            SpellInfo const* spell = sSpellMgr.getSpellInfo(itemSpell.Id);
            if (spell == nullptr)
                continue;

            FoodItem item;
            classify(*spell, item.food, item.drink);
            if (!item.food && !item.drink)
                continue;

            item.entry = entry;
            item.spellId = itemSpell.Id;
            item.spellIndex = i;
            item.level = properties.RequiredLevel;
            item.classes = properties.AllowableClass;
            item.races = properties.AllowableRace;

            // what a vendor sells: plain goods with a price, nothing conjured and nothing that binds
            if (properties.BuyPrice != 0 && !properties.HasFlag(ITEM_FLAG_CONJURED) && properties.Bonding == 0 && properties.Quality <= 1)
                item.price = properties.BuyPrice;

            m_items[entry] = item;
            if (item.price != 0)
                m_sold.push_back(item);
            break;
        }
    }

    std::sort(m_sold.begin(), m_sold.end(), [](FoodItem const& left, FoodItem const& right)
    {
        if (left.level != right.level)
            return left.level > right.level;
        if (left.price != right.price)
            return left.price < right.price;
        return left.entry < right.entry;
    });

    // what a mage makes: a spell that creates one of these items
    for (const auto& [spellId, spell] : *sSpellMgr.getSpellInfoMap())
    {
        if (spell == nullptr)
            continue;

        for (uint8_t i = 0; i < MAX_SPELL_EFFECTS; ++i)
        {
            if (spell->getEffect(i) != static_cast<uint32_t>(SPELL_EFFECT_CREATE_ITEM))
                continue;

            const auto itr = m_items.find(spell->getEffectItemType(i));
            if (itr == m_items.end())
                continue;

            m_conjures.push_back({ spellId, itr->second.level, itr->second.drink && !itr->second.food });
            break;
        }
    }

    std::sort(m_conjures.begin(), m_conjures.end(), [](ConjureSpell const& left, ConjureSpell const& right)
    {
        if (left.level != right.level)
            return left.level > right.level;
        return left.spellId > right.spellId;
    });

    m_isBuilt = true;
    sLogger.info("TestBots : food: {} items to eat or drink, {} of them sold by vendors, {} spells that make them", m_items.size(), m_sold.size(), m_conjures.size());
}

bool BotFood::mayUse(Player& bot, FoodItem const& item) const
{
    if (item.level > bot.getLevel())
        return false;

    if (item.classes > 0 && (item.classes & static_cast<int64_t>(bot.getClassMask())) == 0)
        return false;

    if (item.races > 0 && (static_cast<uint64_t>(item.races) & bot.getRaceMask()) == 0)
        return false;

    return true;
}

uint8_t BotFood::kindFor(Player& bot, uint32_t entry) const
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink)
        return 0;

    const auto itr = m_items.find(entry);
    if (itr == m_items.end() || !mayUse(bot, itr->second))
        return 0;

    if (itr->second.food)
        return KindFood;

    return usesMana(bot) ? KindDrink : uint8_t{ 0 };
}

uint32_t BotFood::countOf(Player& bot, uint8_t kind) const
{
    uint32_t count = 0;
    forEachCarried(bot, [this, &bot, &count, kind](Item& item)
    {
        const auto itr = m_items.find(item.getEntry());
        if (itr == m_items.end() || !mayUse(bot, itr->second))
            return;

        if ((kind == KindFood && itr->second.food) || (kind == KindDrink && itr->second.drink))
            count += item.getStackCount();
    });

    return count;
}

// the best the bot carries: what asks for the highest level
Item* BotFood::pick(Player& bot, bool drink, FoodItem const*& info) const
{
    Item* best = nullptr;
    info = nullptr;

    forEachCarried(bot, [this, &bot, &best, &info, drink](Item& item)
    {
        const auto itr = m_items.find(item.getEntry());
        if (itr == m_items.end() || (drink ? !itr->second.drink : !itr->second.food) || !mayUse(bot, itr->second))
            return;

        if (best == nullptr || itr->second.level > info->level)
        {
            best = &item;
            info = &itr->second;
        }
    });

    return best;
}

// The way the core uses an item for a client: the spell of the item, cast by the player with
// the item as its caster. The core takes the item and keeps its cooldown.
bool BotFood::use(Player& bot, Item& item, FoodItem const& info) const
{
    SpellInfo const* spellInfo = sSpellMgr.getSpellInfo(info.spellId);
    if (spellInfo == nullptr || bot.isCastingSpell() || !bot.cooldownCanCast(item.getItemProperties(), info.spellIndex))
        return false;

    Spell* spell = sSpellMgr.newSpell(&bot, spellInfo, false, nullptr);
    if (spell == nullptr)
        return false;

    spell->setItemCaster(&item);

    SpellCastTargets targets(bot.getGuid());
    return spell->prepare(&targets) == SPELL_CAST_SUCCESS;
}

void BotFood::restStep(Player& bot, BotState& state, bool wantsHealth, bool wantsMana)
{
    FoodState& food = state.food;
    bool hasNothing = false;

    if (worldConfig.bots.eatAndDrink && m_isBuilt)
    {
        // one thing per step: the food first, the drink in the next one
        bool hasUsed = false;
        if (wantsHealth && (food.foodSpell == 0 || !bot.hasAurasWithId(food.foodSpell)))
        {
            FoodItem const* info = nullptr;
            if (Item* item = pick(bot, false, info))
            {
                const uint32_t spellId = info->spellId;
                if (use(bot, *item, *info))
                {
                    food.foodSpell = spellId;
                    food.stockAt = 0;
                    hasUsed = true;
                    ++m_eaten;
                }
            }
            else
            {
                hasNothing = true;
            }
        }

        if (!hasUsed && wantsMana && (food.drinkSpell == 0 || !bot.hasAurasWithId(food.drinkSpell)))
        {
            FoodItem const* info = nullptr;
            if (Item* item = pick(bot, true, info))
            {
                const uint32_t spellId = info->spellId;
                if (use(bot, *item, *info))
                {
                    food.drinkSpell = spellId;
                    food.stockAt = 0;
                    ++m_drunk;
                }
            }
            else
            {
                hasNothing = true;
            }
        }

        // nothing to eat or to drink: it sits and gets back what the core gives who sits
        if (hasNothing && !food.noFoodCounted)
        {
            food.noFoodCounted = true;
            ++m_restsWithoutFood;
        }
    }

    // BotFood.FreeRestPercent: health and mana without food, for load tests
    const uint32_t freePercent = worldConfig.bots.freeRestPercent;
    if (freePercent != 0 && (wantsHealth || wantsMana))
    {
        bot.setHealth(std::min(bot.getMaxHealth(), bot.getHealth() + bot.getMaxHealth() * freePercent / 100 + 1));
        if (bot.getPowerType() == POWER_TYPE_MANA)
            bot.setPower(POWER_TYPE_MANA, std::min(bot.getMaxPower(POWER_TYPE_MANA), bot.getPower(POWER_TYPE_MANA) + bot.getMaxPower(POWER_TYPE_MANA) * freePercent / 100 + 1));

        ++m_freeRestSteps;
    }
}

void BotFood::refreshStock(Player& bot, BotState& state) const
{
    FoodState& food = state.food;
    const uint32_t now = Util::getMSTime();
    if (food.stockAt != 0 && !isReached(now, food.stockAt + StockLookTime))
        return;

    food.stockAt = stamp(now);
    food.foodHave = countOf(bot, KindFood);
    food.drinkHave = usesMana(bot) ? countOf(bot, KindDrink) : 0;
}

bool BotFood::conjureStep(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink || !worldConfig.bots.mageConjures || bot.getClass() != MAGE || m_conjures.empty())
        return false;

    FoodState& food = state.food;
    const uint32_t now = Util::getMSTime();
    if (food.conjureAt != 0 && !isReached(now, food.conjureAt + ConjureLookTime))
        return false;

    food.conjureAt = stamp(now);
    if (bot.isCastingSpell())
        return false;

    food.stockAt = 0;
    refreshStock(bot, state);

    const bool needsDrink = food.drinkHave < worldConfig.bots.buyAtCount;
    const bool needsFood = food.foodHave < worldConfig.bots.buyAtCount;
    if (!needsDrink && !needsFood)
        return false;

    // the best one it knows, water before food
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool drink = pass == 0;
        if (drink ? !needsDrink : !needsFood)
            continue;

        for (ConjureSpell const& conjure : m_conjures)
        {
            if (conjure.drink != drink || conjure.level > bot.getLevel() || !bot.hasSpell(conjure.spellId))
                continue;

            SpellInfo const* spell = sSpellMgr.getSpellInfo(conjure.spellId);
            if (spell == nullptr)
                break;

            if (!bot.movespline->Finalized())
                bot.stopMoving();

            if (bot.castSpell(&bot, spell, false) != SPELL_CAST_SUCCESS)
                break;

            food.stockAt = 0;
            ++m_conjured;
            return true;
        }
    }

    return false;
}

// `wanted` of them for what the bot can pay, never more than half of its money
uint32_t BotFood::buy(Player& bot, FoodItem const& item, uint32_t wanted)
{
    if (wanted == 0 || item.price == 0)
        return 0;

    const uint64_t purse = bot.getCoinage() * SpendPercent / 100;
    const uint32_t count = static_cast<uint32_t>(std::min<uint64_t>(wanted, purse / item.price));
    if (count == 0)
        return 0;

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr || !items->AddItemById(item.entry, count, 0))
        return 0;

    bot.modCoinage(-static_cast<int64_t>(uint64_t{ item.price } * count));
    m_bought += count;
    return count;
}

bool BotFood::needsShopping(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink)
        return false;

    // (a mage makes its own)
    if (worldConfig.bots.mageConjures && bot.getClass() == MAGE)
        return false;

    FoodState& food = state.food;
    const uint32_t now = Util::getMSTime();
    if (food.shopAgainAt != 0 && !isReached(now, food.shopAgainAt))
        return false;

    refreshStock(bot, state);

    const uint32_t limit = worldConfig.bots.buyAtCount;
    const bool isLow = (worldConfig.bots.foodCount != 0 && food.foodHave < limit) || (worldConfig.bots.drinkCount != 0 && usesMana(bot) && food.drinkHave < limit);

    // with a purse that pays for a few of them
    return isLow && bot.getCoinage() >= 100u + bot.getLevel() * 50u;
}

void BotFood::noteNoTown(BotState& state) const
{
    state.food.shopAgainAt = stamp(Util::getMSTime() + ShopPause);
}

void BotFood::buyNear(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink || bot.getWorldMap() == nullptr)
        return;

    FoodState& food = state.food;
    food.stockAt = 0;
    refreshStock(bot, state);

    const bool wantsDrink = usesMana(bot) && food.drinkHave < worldConfig.bots.drinkCount && !(worldConfig.bots.mageConjures && bot.getClass() == MAGE);
    const bool wantsFood = food.foodHave < worldConfig.bots.foodCount && !(worldConfig.bots.mageConjures && bot.getClass() == MAGE);
    if (!wantsDrink && !wantsFood)
        return;

    // what the vendors around the bot sell of it, the best for each kind
    thread_local std::vector<Creature*> s_vendors;
    s_vendors.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), VendorRange, s_vendors);

    FoodItem const* bestFood = nullptr;
    FoodItem const* bestDrink = nullptr;

    for (Creature* vendor : s_vendors)
    {
        if (vendor == nullptr || !vendor->IsInWorld() || !vendor->isAlive() || vendor->isHostileTo(&bot))
            continue;

        std::vector<CreatureItem>* sold = vendor->getSellItems();
        if (sold == nullptr)
            continue;

        for (CreatureItem const& offer : *sold)
        {
            // (not what costs something else than money, and not what a vendor has a few of)
            if (offer.extended_cost != nullptr || offer.max_amount != 0)
                continue;

            const auto itr = m_items.find(offer.itemid);
            if (itr == m_items.end() || itr->second.price == 0 || !mayUse(bot, itr->second))
                continue;

            FoodItem const& item = itr->second;
            if (item.food && (bestFood == nullptr || item.level > bestFood->level || (item.level == bestFood->level && item.price < bestFood->price)))
                bestFood = &item;
            if (item.drink && (bestDrink == nullptr || item.level > bestDrink->level || (item.level == bestDrink->level && item.price < bestDrink->price)))
                bestDrink = &item;
        }
    }

    uint32_t bought = 0;
    if (wantsDrink && bestDrink != nullptr)
        bought += buy(bot, *bestDrink, worldConfig.bots.drinkCount - food.drinkHave);
    if (wantsFood && bestFood != nullptr)
        bought += buy(bot, *bestFood, worldConfig.bots.foodCount - food.foodHave);

    food.stockAt = 0;

    // nobody here sells it, or the bot cannot pay: not back here for the same reason at once
    if (bought == 0)
        food.shopAgainAt = stamp(Util::getMSTime() + ShopPause);
}

void BotFood::stockStep(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink || m_sold.empty())
        return;

    FoodState& food = state.food;
    const uint32_t now = Util::getMSTime();
    if (food.stockAt != 0 && !isReached(now, food.stockAt + StockLookTime))
        return;

    refreshStock(bot, state);

    if (worldConfig.bots.mageConjures && bot.getClass() == MAGE)
        return;

    // (in an instance nobody sells anything)
    WorldMap* map = bot.getWorldMap();
    if (map == nullptr || map->getBaseMap() == nullptr || !map->getBaseMap()->isWorldMap())
        return;

    const uint32_t limit = worldConfig.bots.buyAtCount;
    const bool needsFood = food.foodHave < limit && food.foodHave < worldConfig.bots.foodCount;
    const bool needsDrink = usesMana(bot) && food.drinkHave < limit && food.drinkHave < worldConfig.bots.drinkCount;
    if (!needsFood && !needsDrink)
        return;

    FoodItem const* bestFood = nullptr;
    FoodItem const* bestDrink = nullptr;
    for (FoodItem const& item : m_sold)
    {
        if (!mayUse(bot, item))
            continue;

        if (bestFood == nullptr && item.food)
            bestFood = &item;
        if (bestDrink == nullptr && item.drink)
            bestDrink = &item;
        if (bestFood != nullptr && bestDrink != nullptr)
            break;
    }

    if (needsDrink && bestDrink != nullptr)
        buy(bot, *bestDrink, worldConfig.bots.drinkCount - food.drinkHave);
    if (needsFood && bestFood != nullptr)
        buy(bot, *bestFood, worldConfig.bots.foodCount - food.foodHave);

    food.stockAt = 0;
    refreshStock(bot, state);
}

FoodTotals BotFood::getTotals() const
{
    FoodTotals totals;
    totals.eaten = m_eaten.load();
    totals.drunk = m_drunk.load();
    totals.bought = m_bought.load();
    totals.conjured = m_conjured.load();
    totals.restsWithoutFood = m_restsWithoutFood.load();
    totals.freeRestSteps = m_freeRestSteps.load();
    return totals;
}
