/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <unordered_map>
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
// a town, a mage conjures them, what it loots it keeps. A bot of a group has no trips to a
// town: it pays the price of the vendors and has them, see stockStep().
//
// Only the bot itself is touched, on the thread that updates it. The tables are built once
// and only read afterwards, the counters are atomic.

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
    };

    struct FoodTotals
    {
        uint64_t eaten = 0;             // food items used
        uint64_t drunk = 0;             // drinks used
        uint64_t bought = 0;            // items bought
        uint64_t conjured = 0;          // casts of a mage that made food or water
        uint64_t restsWithoutFood = 0;  // rests in which a bot had nothing to eat or to drink
        uint64_t freeRestSteps = 0;     // steps in which health and mana were given without food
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

        /// A bot without trips to a town that has run low pays for what it needs and has it.
        /// Not in an instance.
        void stockStep(Player& bot, BotState& state);

        /// The bot has run low on what it eats or drinks and can pay for more: a reason to go to a town.
        [[nodiscard]] bool needsShopping(Player& bot, BotState& state);

        /// In a town: bought from a vendor next to the bot that sells what it may use.
        void buyNear(Player& bot, BotState& state);

        /// The bot found no town: it does not ask for one again for a while.
        void noteNoTown(BotState& state) const;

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
        uint32_t buy(Player& bot, FoodItem const& item, uint32_t wanted);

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
    };
}

#define sBotFood Bots::BotFood::getInstance()
