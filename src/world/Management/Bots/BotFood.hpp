/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Item;
class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// Food and drink of the bots
//
// A bot that rests eats and drinks like a player: it uses a food item for its health and a
// drink for its mana, with the spell of the item and the item as its caster, the way the core
// does it for a client. The core does the rest: it sits the bot down, gives health and mana
// while the aura lasts, takes one item of the stack, keeps the cooldown, and ends the meal
// when the bot is hit or stands up.
//
// What food and drink is, is read from the items once: an item to consume whose spell ends
// when its target stands up and raises the regeneration of health or of mana. No list of
// items is kept in the code.
//
// A bot gets them like a player: it buys them from a vendor that sells them when it is in
// a town, a mage conjures them, what it loots it keeps. Nothing appears in a bag without a
// vendor next to the bot: a bot that hunts alone buys where it sells, every other bot rides
// to the next town for it (see BotMgr::foodTrip()), and in an instance nobody buys. A mage
// of a group makes more than it needs and hands it to the members that have none.
//
// Only the bot itself is touched, on the thread that updates it; a mage that hands something
// over also puts it into the bags of a member on its own map, as a trade does. The tables
// are built once and only read afterwards, the counters are atomic.

namespace Bots
{
    struct BotState;

    /// the part of the state of a bot that belongs to its meals
    struct FoodState
    {
        uint32_t restTimer = 0;         // ms it has rested without a break
        bool restOver = false;          // it stood up before it was full: not again before its next fight
        bool noFoodCounted = false;     // this rest is counted as one without food or drink
        uint32_t foodSpell = 0;         // the spell of what it ate last
        uint32_t drinkSpell = 0;        // ... and drank last
        uint32_t stockAt = 0;           // ms time of its last look at what it carries, 0: never
        uint32_t foodHave = 0;          // ... food it carried then
        uint32_t drinkHave = 0;         // ... and drink
        uint32_t shopAgainAt = 0;       // ms time before which a town is no place to buy for it, 0: none
        uint32_t conjureAt = 0;         // mage: ms time of its last try to conjure, 0: never
        uint8_t causeCounted = 0;       // bits: why it had nothing is counted for this rest (1 food, 2 drink, 4 refused)

        // a mage of a group
        uint32_t shareAt = 0;           // ms time of its last look at what its members carry, 0: never
        uint32_t shareUntil = 0;        // ms time at which it gives up walking to the member
        uint64_t shareGuid = 0;         // the member it walks to with food or water, 0: none
        bool shareWanted = false;       // a member has run out: it makes more than it needs itself

        // the trip to a vendor of a bot that does not hunt alone, see BotMgr::foodTrip()
        uint8_t tripStage = 0;          // 0: none, 1: to the town, 2: back
        bool soloTrip = false;          // a bot that hunts alone is on its way to a town for food and drink
        uint8_t tripTries = 0;          // places of the town it found nobody at who sells it
        uint32_t tripLookAt = 0;        // ms time it last asked itself whether it has to go, 0: never
        uint32_t tripUntil = 0;         // ms time at which the trip is given up
        uint32_t tripMap = 0;           // the map of the trip
        float tripDistance = 0.0f;      // the nearest it has been to where it goes
        LocationVector tripTarget;      // where in the town
        LocationVector tripBack;        // where it came from
    };

    struct FoodTotals
    {
        uint64_t eaten = 0;             // food items used
        uint64_t drunk = 0;             // drinks used
        uint64_t bought = 0;            // items bought
        uint64_t conjured = 0;          // casts of a mage that made food or water
        uint64_t restsWithoutFood = 0;  // rests in which a bot had nothing to eat or to drink
        uint64_t freeRestSteps = 0;     // steps in which health and mana were given without food
        uint64_t shared = 0;            // items a mage handed to a member of its group
        uint64_t trips = 0;             // trips to a vendor for food and drink that were begun
        uint64_t tripsArrived = 0;      // ... that came to the vendor
        uint64_t tripsGivenUp = 0;      // ... that ended on the road: called away, or too long
        uint64_t tripsLogout = 0;       // ... that ended with the session of the bot
        uint64_t tripsReplaced = 0;     // ... of a bot that hunts alone that something else took the place of
        uint64_t startItems = 0;        // food and drink a bot had in its bags when it was seen first

        // what a bot that wanted food or drink did at the vendors around it
        uint64_t visits = 0;
        uint64_t visitsBought = 0;      // it bought
        uint64_t visitNoVendor = 0;     // no vendor in reach
        uint64_t visitNothing = 0;      // the vendors in reach sell nothing it may use
        uint64_t visitNoMoney = 0;      // it cannot pay for one
        uint64_t visitBagsFull = 0;     // nothing went into its bags

        // why a bot had nothing, once per rest for food and once for drink
        uint64_t noItem = 0;            // nothing of it in its bags, and money for it
        uint64_t noMoney = 0;           // nothing of it in its bags, and no money to go shopping
        uint64_t onCooldown = 0;        // it has one and its cooldown runs
        uint64_t notUsable = 0;         // it has one that it may not use, or the core refused the use
    };

    class BotFood
    {
    private:
        BotFood() = default;
        ~BotFood() = default;

    public:
        static BotFood& getInstance();

        BotFood(BotFood&&) = delete;
        BotFood(BotFood const&) = delete;
        BotFood& operator=(BotFood&&) = delete;
        BotFood& operator=(BotFood const&) = delete;

        /// World thread, once, after the world database and the spells are loaded.
        void build();

        /// A bot that sits and rests, once per step: it eats when it wants health and drinks
        /// when it wants mana, when it has something and the meal before is over.
        void restStep(Player& bot, BotState& state, bool wantsHealth, bool wantsMana);

        /// A mage that has run low makes its own. true: it casts, the step of the bot is used.
        bool conjureStep(Player& bot, BotState& state);

        /// A mage of a group hands food and water to a member next to it that has little, any
        /// other member some of what it can spare to one that has nothing, and walks the few
        /// steps to it. true: the step of the bot is used.
        bool shareStep(Player& bot, BotState& state);

        /// A bot that is seen for the first time has the money of a character of its level:
        /// what BotFood.StartStocks full stocks cost. It is never given the items.
        void giveStartMoney(Player& bot) const;

        /// A bot that does not hunt alone sets out for a vendor (for the statistics).
        void noteTrip();
        void noteTripArrived();
        void noteTripGivenUp();
        void noteTripLogout();
        void noteTripReplaced();

        /// A bot that is seen for the first time in a server run and carries no food (no
        /// drink) has what a character of its level carries: BotFood.StartItems.
        void giveStartItems(Player& bot);

        /// What of the two the bot has run low on.
        void needs(Player& bot, BotState& state, bool& food, bool& drink) const;

        /// The bot has run low on what it eats or drinks and can pay for more: a reason to go to a town.
        [[nodiscard]] bool needsShopping(Player& bot, BotState& state);

        /// In a town: bought from a vendor next to the bot that sells what it may use, the
        /// best it can pay for in full, else the cheapest. false: nobody here sold it anything.
        bool buyNear(Player& bot, BotState& state);

        /// The bot found no town: it does not ask for one again for a while.
        void noteNoTown(BotState& state) const;

        /// A creature with this entry sells food or drink for money, as much as one wants.
        /// The lowest level that its food and its drink ask for come back, NoFoodLevel for none.
        [[nodiscard]] bool isSoldBy(uint32_t entry, uint32_t& foodLevel, uint32_t& drinkLevel) const;

        /// 0: not food or drink for this bot, 1: food, 2: drink.
        [[nodiscard]] uint8_t kindFor(Player& bot, uint32_t entry) const;

        /// What the bot carries of that kind (1: food, 2: drink).
        [[nodiscard]] uint32_t countOf(Player& bot, uint8_t kind) const;

        [[nodiscard]] FoodTotals getTotals() const;

    private:
        struct FoodItem
        {
            uint32_t entry = 0;
            uint32_t spellId = 0;
            uint32_t spellIndex = 0;
            uint32_t level = 0;         // level the item asks for
            uint32_t price = 0;         // copper for one, 0: no vendor sells it
            int64_t classes = 0;        // who may use it, as the item says it
            int32_t races = 0;
            bool food = false;
            bool drink = false;
        };

        struct ConjureSpell
        {
            uint32_t spellId = 0;
            uint32_t level = 0;         // level of the item it makes
            bool drink = false;
        };

        [[nodiscard]] bool mayUse(Player& bot, FoodItem const& item) const;
        [[nodiscard]] Item* pick(Player& bot, bool drink, FoodItem const*& info) const;
        bool use(Player& bot, Item& item, FoodItem const& info) const;
        void refreshStock(Player& bot, BotState& state) const;
        uint32_t buy(Player& bot, FoodItem const& item, uint32_t wanted, uint64_t budget, uint32_t lot);
        void noteNothing(Player& bot, FoodState& food, bool drink);
        [[nodiscard]] uint32_t spareFor(Player& bot, Player& taker, bool drink, uint32_t& entry) const;
        uint32_t give(Player& bot, Player& taker, bool drink);

        std::unordered_map<uint32_t, FoodItem> m_items;
        std::vector<FoodItem> m_sold;           // what vendors sell, the highest level first
        std::vector<ConjureSpell> m_conjures;   // the highest level first
        bool m_isBuilt = false;

        std::atomic<uint64_t> m_eaten = 0;
        std::atomic<uint64_t> m_drunk = 0;
        std::atomic<uint64_t> m_bought = 0;
        std::atomic<uint64_t> m_conjured = 0;
        std::atomic<uint64_t> m_restsWithoutFood = 0;
        std::atomic<uint64_t> m_freeRestSteps = 0;
        std::atomic<uint64_t> m_shared = 0;
        std::atomic<uint64_t> m_trips = 0;
        std::atomic<uint64_t> m_tripsArrived = 0;
        std::atomic<uint64_t> m_tripsGivenUp = 0;
        std::atomic<uint64_t> m_tripsLogout = 0;
        std::atomic<uint64_t> m_tripsReplaced = 0;
        std::atomic<uint64_t> m_startItems = 0;

        std::mutex m_startMutex;
        std::unordered_set<uint32_t> m_startGiven;      // bots that had their start items in this server run
        std::atomic<uint64_t> m_visits = 0;
        std::atomic<uint64_t> m_visitsBought = 0;
        std::atomic<uint64_t> m_visitNoVendor = 0;
        std::atomic<uint64_t> m_visitNothing = 0;
        std::atomic<uint64_t> m_visitNoMoney = 0;
        std::atomic<uint64_t> m_visitBagsFull = 0;
        std::atomic<uint64_t> m_noItem = 0;
        std::atomic<uint64_t> m_noMoney = 0;
        std::atomic<uint64_t> m_onCooldown = 0;
        std::atomic<uint64_t> m_notUsable = 0;
    };
}

#define sBotFood Bots::BotFood::getInstance()
