/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotFood.hpp"
#include "BotMgr.hpp"
#include "BotWorld.hpp"

#include "Logging/Logger.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/ObjectMgr.hpp"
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
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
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
    constexpr uint32_t ShopAgain = 600000;          // ms a bot that has bought does not go shopping again
    constexpr uint32_t ConjureLookTime = 20000;     // ms between two looks of a mage at what it has
    constexpr float VendorRange = 80.0f;            // yards around a bot in a town in which it buys
    constexpr uint32_t SpendPercent = 80;           // of its money a bot spends in one visit at most
    constexpr uint32_t ShareLookTime = 10000;       // ms between two looks of a mage at what its members carry
    constexpr uint32_t ShareWalkTime = 6000;        // ms a mage walks to a member at most
    constexpr float ShareWalkRange = 30.0f;         // yards a member may be away for the mage to go to it
    constexpr float TradeRange = 5.0f;              // yards within which one player hands something to another
    constexpr uint32_t ShareCount = 10;             // items of a kind a mage hands over at once, and has ready for it
    constexpr uint32_t MoveIdShare = 0xB076;

    // the money below which a bot does not go shopping
    uint32_t smallPurse(Player& bot)
    {
        return 100u + bot.getLevel() * 50u;
    }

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

bool BotFood::isSoldBy(uint32_t entry, uint32_t& foodLevel, uint32_t& drinkLevel) const
{
    foodLevel = NoFoodLevel;
    drinkLevel = NoFoodLevel;

    std::vector<CreatureItem>* sold = sObjectMgr.getVendorList(entry);
    if (sold == nullptr)
        return false;

    for (CreatureItem const& offer : *sold)
    {
        if (offer.extended_cost != nullptr || offer.max_amount != 0)
            continue;

        const auto itr = m_items.find(offer.itemid);
        if (itr == m_items.end() || itr->second.price == 0)
            continue;

        if (itr->second.food)
            foodLevel = std::min(foodLevel, itr->second.level);
        if (itr->second.drink)
            drinkLevel = std::min(drinkLevel, itr->second.level);
    }

    return foodLevel != NoFoodLevel || drinkLevel != NoFoodLevel;
}

void BotFood::needs(Player& bot, BotState& state, bool& food, bool& drink) const
{
    refreshStock(bot, state);

    const uint32_t limit = worldConfig.bots.buyAtCount;
    food = worldConfig.bots.foodCount != 0 && state.food.foodHave < limit;
    drink = worldConfig.bots.drinkCount != 0 && usesMana(bot) && state.food.drinkHave < limit;
}

void BotFood::giveStartItems(Player& bot)
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink || !worldConfig.bots.foodStartItems)
        return;

    // once per bot and server run: after that it buys
    {
        std::lock_guard<std::mutex> guard(m_startMutex);
        if (!m_startGiven.insert(bot.getGuidLow()).second)
            return;
    }

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return;

    for (int pass = 0; pass < 2; ++pass)
    {
        const bool drink = pass == 1;
        const uint32_t wanted = drink ? worldConfig.bots.drinkCount : worldConfig.bots.foodCount;
        if (wanted == 0 || (drink && !usesMana(bot)) || countOf(bot, drink ? KindDrink : KindFood) != 0)
            continue;

        // the best one that vendors sell for its level
        for (FoodItem const& item : m_sold)
        {
            if ((drink ? !item.drink : !item.food) || !mayUse(bot, item))
                continue;

            const uint32_t before = items->GetItemCount(item.entry);
            items->AddItemById(item.entry, wanted, 0);
            const uint32_t after = items->GetItemCount(item.entry);
            if (after > before)
                m_startItems += after - before;
            break;
        }
    }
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
                const bool wasReady = bot.cooldownCanCast(item->getItemProperties(), info->spellIndex);
                if (use(bot, *item, *info))
                {
                    food.foodSpell = spellId;
                    food.stockAt = 0;
                    hasUsed = true;
                    ++m_eaten;
                }
                else if ((food.causeCounted & 4) == 0 && !bot.isCastingSpell())
                {
                    food.causeCounted |= 4;
                    ++(wasReady ? m_notUsable : m_onCooldown);
                }
            }
            else
            {
                hasNothing = true;
                noteNothing(bot, food, false);
            }
        }

        if (!hasUsed && wantsMana && (food.drinkSpell == 0 || !bot.hasAurasWithId(food.drinkSpell)))
        {
            FoodItem const* info = nullptr;
            if (Item* item = pick(bot, true, info))
            {
                const uint32_t spellId = info->spellId;
                const bool wasReady = bot.cooldownCanCast(item->getItemProperties(), info->spellIndex);
                if (use(bot, *item, *info))
                {
                    food.drinkSpell = spellId;
                    food.stockAt = 0;
                    ++m_drunk;
                }
                else if ((food.causeCounted & 4) == 0 && !bot.isCastingSpell())
                {
                    food.causeCounted |= 4;
                    ++(wasReady ? m_notUsable : m_onCooldown);
                }
            }
            else
            {
                hasNothing = true;
                noteNothing(bot, food, true);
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

// Why the bot has nothing to eat (or to drink), counted once per rest: it carries one that
// is not for it, it has no money to go shopping, or it has money and did not get to a vendor.
void BotFood::noteNothing(Player& bot, FoodState& food, bool drink)
{
    const uint8_t bit = drink ? uint8_t{ 2 } : uint8_t{ 1 };
    if ((food.causeCounted & bit) != 0)
        return;

    food.causeCounted |= bit;

    bool carriesOne = false;
    forEachCarried(bot, [this, &carriesOne, drink](Item& item)
    {
        const auto itr = m_items.find(item.getEntry());
        if (itr != m_items.end() && (drink ? itr->second.drink : itr->second.food))
            carriesOne = true;
    });

    if (carriesOne)
        ++m_notUsable;
    else if (bot.getCoinage() < smallPurse(bot) && !(worldConfig.bots.mageConjures && bot.getClass() == MAGE))
        ++m_noMoney;
    else
        ++m_noItem;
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

    // (for a member that has none it makes some more than it keeps for itself)
    const uint32_t enough = worldConfig.bots.buyAtCount + (food.shareWanted ? ShareCount : 0u);
    const bool needsDrink = food.drinkHave < enough;
    const bool needsFood = food.foodHave < enough;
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

// `wanted` of them, or as many as `budget` copper pay for. A vendor sells `lot` of them for
// the price of the item. What counts is what is in the bags afterwards: full bags take a
// part of it or nothing.
uint32_t BotFood::buy(Player& bot, FoodItem const& item, uint32_t wanted, uint64_t budget, uint32_t lot)
{
    if (wanted == 0 || item.price == 0 || lot == 0)
        return 0;

    const uint64_t purse = std::min<uint64_t>(budget, bot.getCoinage());
    const uint32_t count = static_cast<uint32_t>(std::min<uint64_t>(wanted, purse * lot / item.price));
    if (count == 0)
        return 0;

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return 0;

    const uint32_t before = items->GetItemCount(item.entry);
    items->AddItemById(item.entry, count, 0);
    const uint32_t after = items->GetItemCount(item.entry);
    if (after <= before)
        return 0;

    const uint32_t added = after - before;
    const uint64_t cost = (uint64_t{ item.price } * added + lot - 1) / lot;
    bot.modCoinage(-static_cast<int64_t>(std::min<uint64_t>(cost, bot.getCoinage())));
    m_bought += added;
    return added;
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
    return isLow && bot.getCoinage() >= smallPurse(bot);
}

void BotFood::noteNoTown(BotState& state) const
{
    state.food.shopAgainAt = stamp(Util::getMSTime() + ShopPause);
}

void BotFood::noteTrip()
{
    ++m_trips;
}

void BotFood::noteTripArrived()
{
    ++m_tripsArrived;
}

void BotFood::noteTripGivenUp()
{
    ++m_tripsGivenUp;
}

void BotFood::noteTripLogout()
{
    ++m_tripsLogout;
}

void BotFood::noteTripReplaced()
{
    ++m_tripsReplaced;
}

void BotFood::giveStartMoney(Player& bot) const
{
    const uint32_t stocks = worldConfig.bots.foodStartStocks;
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink || stocks == 0)
        return;

    // what the best food and the best drink for its level cost at a vendor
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

    uint64_t stock = 0;
    if (bestFood != nullptr)
        stock += uint64_t{ bestFood->price } * worldConfig.bots.foodCount;
    if (bestDrink != nullptr && usesMana(bot))
        stock += uint64_t{ bestDrink->price } * worldConfig.bots.drinkCount;

    // (and never less than what a bot goes shopping with)
    const uint64_t money = std::max<uint64_t>(stock * stocks, smallPurse(bot));
    if (bot.getCoinage() < money)
        bot.setCoinage(money);
}

bool BotFood::buyNear(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink || bot.getWorldMap() == nullptr)
        return true;

    FoodState& food = state.food;
    food.stockAt = 0;
    refreshStock(bot, state);

    const bool isMaker = worldConfig.bots.mageConjures && bot.getClass() == MAGE;
    const uint32_t wantDrink = !isMaker && usesMana(bot) && food.drinkHave < worldConfig.bots.drinkCount ? worldConfig.bots.drinkCount - food.drinkHave : 0u;
    const uint32_t wantFood = !isMaker && food.foodHave < worldConfig.bots.foodCount ? worldConfig.bots.foodCount - food.foodHave : 0u;
    if (wantDrink == 0 && wantFood == 0)
        return true;

    // what it spends here, shared between the two kinds when it wants both
    const uint64_t budget = bot.getCoinage() * SpendPercent / 100 / (wantDrink != 0 && wantFood != 0 ? 2u : 1u);

    // What the vendors around the bot sell of it. For each kind the best one of which it can
    // pay all it wants, and the cheapest one for a bot that cannot pay for any in full.
    // (A vendor sells a lot of some for the price of the item: `lot`.)
    struct Choice
    {
        FoodItem const* full = nullptr;
        uint32_t fullLot = 1;
        FoodItem const* cheapest = nullptr;
        uint32_t cheapestLot = 1;
    };

    const auto consider = [budget](Choice& choice, FoodItem const& item, uint32_t wanted, uint32_t lot)
    {
        if (uint64_t{ item.price } * wanted <= budget * lot
            && (choice.full == nullptr || item.level > choice.full->level
                || (item.level == choice.full->level && uint64_t{ item.price } * choice.fullLot < uint64_t{ choice.full->price } * lot)))
        {
            choice.full = &item;
            choice.fullLot = lot;
        }

        if (choice.cheapest == nullptr || uint64_t{ item.price } * choice.cheapestLot < uint64_t{ choice.cheapest->price } * lot)
        {
            choice.cheapest = &item;
            choice.cheapestLot = lot;
        }
    };

    thread_local std::vector<Creature*> s_vendors;
    s_vendors.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), VendorRange, s_vendors);

    Choice foodChoice;
    Choice drinkChoice;
    bool sawVendor = false;

    for (Creature* vendor : s_vendors)
    {
        if (vendor == nullptr || !vendor->IsInWorld() || !vendor->isAlive() || vendor->isHostileTo(&bot))
            continue;

        std::vector<CreatureItem>* sold = vendor->getSellItems();
        if (sold == nullptr)
            continue;

        sawVendor = true;

        for (CreatureItem const& offer : *sold)
        {
            // (not what costs something else than money, and not what a vendor has a few of)
            if (offer.extended_cost != nullptr || offer.max_amount != 0)
                continue;

            const auto itr = m_items.find(offer.itemid);
            if (itr == m_items.end() || itr->second.price == 0 || !mayUse(bot, itr->second))
                continue;

            FoodItem const& item = itr->second;
            const uint32_t lot = std::max<uint32_t>(offer.amount, 1);
            if (item.food && wantFood != 0)
                consider(foodChoice, item, wantFood, lot);
            if (item.drink && wantDrink != 0)
                consider(drinkChoice, item, wantDrink, lot);
        }
    }

    uint32_t bought = 0;
    bool couldPay = false;
    if (drinkChoice.cheapest != nullptr)
    {
        const bool full = drinkChoice.full != nullptr;
        FoodItem const& drink = full ? *drinkChoice.full : *drinkChoice.cheapest;
        const uint32_t lot = full ? drinkChoice.fullLot : drinkChoice.cheapestLot;
        couldPay = couldPay || budget * lot >= drink.price;
        bought += buy(bot, drink, wantDrink, budget, lot);
    }

    if (foodChoice.cheapest != nullptr)
    {
        const bool full = foodChoice.full != nullptr;
        FoodItem const& meal = full ? *foodChoice.full : *foodChoice.cheapest;
        const uint32_t lot = full ? foodChoice.fullLot : foodChoice.cheapestLot;
        couldPay = couldPay || budget * lot >= meal.price;
        bought += buy(bot, meal, wantFood, budget, lot);
    }

    food.stockAt = 0;

    // how the visit went, for the statistics
    ++m_visits;
    if (bought != 0)
        ++m_visitsBought;
    else if (!sawVendor)
        ++m_visitNoVendor;
    else if (drinkChoice.cheapest == nullptr && foodChoice.cheapest == nullptr)
        ++m_visitNothing;
    else if (!couldPay)
        ++m_visitNoMoney;
    else
        ++m_visitBagsFull;

    // Not back at once: with what it has now it plays for a while, and where nobody sells
    // it or it cannot pay it does not come again for the same reason.
    food.shopAgainAt = stamp(Util::getMSTime() + (bought != 0 ? ShopAgain : ShopPause));
    return bought != 0;
}

// What the mage can spare for `taker` of one kind: the count, and the item in `entry`.
uint32_t BotFood::spareFor(Player& bot, Player& taker, bool drink, uint32_t& entry) const
{
    const uint32_t limit = worldConfig.bots.buyAtCount;
    if ((drink ? worldConfig.bots.drinkCount : worldConfig.bots.foodCount) == 0 || (drink && !usesMana(taker)))
        return 0;

    if (countOf(taker, drink ? KindDrink : KindFood) >= limit)
        return 0;

    FoodItem const* info = nullptr;
    if (pick(bot, drink, info) == nullptr || !mayUse(taker, *info))
        return 0;

    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return 0;

    // (it keeps what it needs itself)
    const uint32_t have = items->GetItemCount(info->entry);
    if (have <= limit)
        return 0;

    entry = info->entry;
    return std::min(have - limit, ShareCount);
}

// From the bags of the mage into the bags of the member, as the two sides of a trade.
uint32_t BotFood::give(Player& bot, Player& taker, bool drink)
{
    uint32_t entry = 0;
    const uint32_t count = spareFor(bot, taker, drink, entry);
    if (count == 0)
        return 0;

    ItemInterface* from = bot.getItemInterface();
    ItemInterface* to = taker.getItemInterface();
    if (from == nullptr || to == nullptr || !to->AddItemById(entry, count, 0))
        return 0;

    from->RemoveItemAmt(entry, count);
    m_shared += count;
    return count;
}

bool BotFood::shareStep(Player& bot, BotState& state)
{
    if (!m_isBuilt || !worldConfig.bots.eatAndDrink || state.partyGuids.empty())
        return false;

    // A mage makes what it gives and gives to who has little. Everybody else gives of what it
    // has more of than it needs, to a member that has nothing left: in an instance nobody buys.
    const bool isMage = worldConfig.bots.mageConjures && bot.getClass() == MAGE;

    FoodState& food = state.food;
    const uint32_t now = Util::getMSTime();
    Player* taker = nullptr;

    if (food.shareGuid != 0)
    {
        // on its way to a member
        taker = bot.getWorldMapPlayer(food.shareGuid);
        if (isReached(now, food.shareUntil) || taker == nullptr || !taker->IsInWorld() || !taker->isAlive() || taker->isInCombat())
        {
            food.shareGuid = 0;
            return false;
        }
    }
    else
    {
        if (food.shareAt != 0 && !isReached(now, food.shareAt + ShareLookTime))
            return false;

        food.shareAt = stamp(now);
        food.shareWanted = false;

        if (bot.isCastingSpell())
            return false;

        for (const uint64_t guid : state.partyGuids)
        {
            // (a bot of its group; a player asks for it and gets it in a trade window)
            Player* member = bot.getWorldMapPlayer(guid);
            if (member == nullptr || !member->IsInWorld() || !member->isAlive() || member->isInCombat()
                || member->getSession() == nullptr || member->getSession()->getBotState() == nullptr)
                continue;

            if (worldConfig.bots.mageConjures && member->getClass() == MAGE)
                continue;

            if (bot.CalcDistance(member) > ShareWalkRange)
                continue;

            const uint32_t limit = isMage ? worldConfig.bots.buyAtCount : 1u;
            const bool lacksFood = worldConfig.bots.foodCount != 0 && countOf(*member, KindFood) < limit;
            const bool lacksDrink = worldConfig.bots.drinkCount != 0 && usesMana(*member) && countOf(*member, KindDrink) < limit;
            if (!lacksFood && !lacksDrink)
                continue;

            // (the next time it conjures it makes more)
            food.shareWanted = isMage;

            uint32_t entry = 0;
            if (spareFor(bot, *member, true, entry) == 0 && spareFor(bot, *member, false, entry) == 0)
                continue;

            taker = member;
            break;
        }

        if (taker == nullptr)
            return false;

        food.shareGuid = taker->getGuid();
        food.shareUntil = stamp(now + ShareWalkTime);
    }

    // the few steps to it, as for a trade
    if (bot.CalcDistance(taker) > TradeRange)
    {
        if (bot.movespline->Finalized() && !bot.isCastingSpell())
            bot.getMovementManager()->movePoint(MoveIdShare, taker->GetPositionX(), taker->GetPositionY(), taker->GetPositionZ(), true);
        return true;
    }

    give(bot, *taker, true);
    give(bot, *taker, false);

    food.shareGuid = 0;
    food.stockAt = 0;
    return true;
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
    totals.shared = m_shared.load();
    totals.trips = m_trips.load();
    totals.tripsArrived = m_tripsArrived.load();
    totals.tripsGivenUp = m_tripsGivenUp.load();
    totals.tripsLogout = m_tripsLogout.load();
    totals.tripsReplaced = m_tripsReplaced.load();
    totals.startItems = m_startItems.load();
    totals.visits = m_visits.load();
    totals.visitsBought = m_visitsBought.load();
    totals.visitNoVendor = m_visitNoVendor.load();
    totals.visitNothing = m_visitNothing.load();
    totals.visitNoMoney = m_visitNoMoney.load();
    totals.visitBagsFull = m_visitBagsFull.load();
    totals.noItem = m_noItem.load();
    totals.noMoney = m_noMoney.load();
    totals.onCooldown = m_onCooldown.load();
    totals.notUsable = m_notUsable.load();
    return totals;
}
