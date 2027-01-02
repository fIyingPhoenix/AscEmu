/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Creature;
class Item;
class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// What a bot owns and looks after: its mount, its bags, its equipment and its hearthstone
//
// - From the level on at which the trainers of this build teach riding a bot has the skill
//   and a mount a vendor sells to its race. It casts the spell of the mount and stands still
//   for it, and it is down again when something hits it or when it goes indoors.
// - In a town it puts bags into its empty bag slots: those it has looted, then the largest
//   one a vendor around it sells for a part of its money.
// - When its equipment is nearly broken it goes to a town for the repair. An innkeeper there
//   makes the place its home, and with hardly anything left to wear it goes back to it with
//   its hearthstone.
//
// Everything but build() runs on the thread of the map of the bot.

namespace Bots
{
    struct BotState;

    enum class MountStep : uint8_t
    {
        None,       ///< it has no mount, or may not ride here
        Casting,    ///< stands still for the spell
        Sits
    };

    /// the part of the state of a bot that belongs to what it owns. Times are ms times, 0: none
    struct UpkeepState
    {
        uint32_t mountSpell = 0;        // the spell of its mount, 0: none
        uint32_t mountSpeed = 0;        // percent it is faster with it
        uint32_t mountAt = 0;           // the next try to get on it
        uint32_t flySpell = 0;          // the spell of its flying mount, 0: none
        uint32_t flySpeed = 0;          // percent it is faster with it in the air
        uint32_t flyCastTime = 0;       // ms
        uint32_t flyType = 0;           // from 4.x on: the type of it, its speed comes from there
        bool hasPlainMount = false;     // sits on a display alone, without a spell
        bool isHearthing = false;       // has begun to use its hearthstone
        uint32_t hearthCastAt = 0;      // last seen casting it
    };

    struct UpkeepTotals
    {
        uint64_t mounted = 0;
        uint64_t bags = 0;              // bags put on
        uint64_t repairTrips = 0;       // trips to a town for broken equipment
        uint64_t banked = 0;            // stacks brought to a bank
        uint64_t unbanked = 0;          // ... and taken from it
        uint64_t hearthstones = 0;
    };

    class BotUpkeep
    {
    public:
        static BotUpkeep& getInstance();

        /// World thread, once, after the world database is loaded: mounts, riding and bags.
        void build();

        /// Once per session, when the bot is set up for its level: its riding skill and mount.
        void prepare(Player& bot, BotState& state) const;

        /// Looks again at which mounts the bot has, and learns those in its bags. Only for bots
        /// that have to buy them, see BotTraining.hpp.
        void refreshMounts(Player& bot, BotState& state) const;

        /// the item is a mount of a vendor
        [[nodiscard]] bool isMountItem(uint32_t entry) const { return m_mountItems.contains(entry); }

        /// The items of the best mounts the bot can ride and pay, and that are better than what it has.
        [[nodiscard]] std::vector<uint32_t> findMountsToBuy(Player& bot, uint64_t budget) const;

        /// Buys one of them from the vendor and learns it. False: it has none for the bot.
        bool buyMount(Player& bot, BotState& state, Creature& vendor, uint64_t budget) const;

        /// The materials its recipes need and its bags lack, from its bank. Only with a banker around.
        void takeFromBank(Player& bot, BotState const& state);

        /// ... and there, when its bags have little room left.
        void bringToBank(Player& bot, BotState const& state);

        /// Arrows or bullets for what the bot shoots with, from a vendor around it.
        void buyAmmo(Player& bot);

        /// This build has mounts with a spell, a bot without one goes on foot.
        [[nodiscard]] bool hasMounts() const { return !m_mounts.empty(); }

        /// Gets on the mount, or goes on with it.
        MountStep mount(Player& bot, BotState& state);

        /// The same with its flying mount. Off the other one first.
        MountStep mountFlying(Player& bot, BotState& state);

        /// The flying mount of the bot would fly here. Always so before 4.x, there the spell says it.
        [[nodiscard]] static bool isFlyingHere(Player& bot, UpkeepState const& upkeep);

        /// Lowest durability of what the bot wears, in percent. 100: nothing can break.
        [[nodiscard]] static uint32_t lowestDurability(Player& bot);

        /// The equipment has to be repaired.
        [[nodiscard]] static bool needsRepair(Player& bot);

        /// The bot sets out to a town for a repair (counted only).
        void noteRepairTrip() { m_repairTrips.fetch_add(1, std::memory_order_relaxed); }

        /// Hardly anything left to wear: begins to use the hearthstone. True: it does.
        bool useHearthstone(Player& bot);

        /// Its hearthstone is ready, and its home is far away on this map.
        [[nodiscard]] static bool canGoHome(Player& bot);

        /// Begins to use its hearthstone. True: it does.
        bool goHome(Player& bot);

        /// The bot has arrived in a town: bags, and a word with the innkeeper.
        void visitTown(Player& bot);

        [[nodiscard]] UpkeepTotals getTotals() const;

    private:
        struct Mount
        {
            uint32_t spell = 0;
            uint32_t type = 0;              // from 4.x on, see MountType.dbc
            uint32_t speed = 0;             // percent
            uint32_t level = 0;
            uint32_t riding = 0;            // value of the skill it asks for
            int32_t races = 0;
            int64_t classes = 0;
            uint32_t faction = 0;
            uint32_t standing = 0;
            uint32_t item = 0;              // what a vendor sells
            uint64_t price = 0;             // copper
            bool isTaught = false;          // the item teaches the spell, else the bot needs it in its bags
        };

        struct RidingRank
        {
            uint32_t level = 0;
            uint16_t step = 0;
        };

        /// The fastest of them it may have, and the skill for it. nullptr: none
        Mount const* chooseMount(Player& bot, std::vector<Mount> const& mounts) const;
        void chooseMounts(Player& bot, BotState& state) const;
        [[nodiscard]] static bool isForBot(Player& bot, Mount const& mount);
        [[nodiscard]] static bool owns(Player& bot, Mount const& mount);
        static bool canRide(Player& bot, Mount const& mount);
        MountStep castMount(Player& bot, BotState& state, uint32_t spellId, uint32_t& nextAt);

        [[nodiscard]] static Item* findHearthstone(Player& bot);
        void wearLootedBags(Player& bot);
        void buyBags(Player& bot);
        [[nodiscard]] uint32_t ridingLevel(uint32_t skillValue) const;

        // written once by build, then only read
        std::vector<Mount> m_mounts;
        std::vector<Mount> m_flyingMounts;
        std::unordered_set<uint32_t> m_mountItems;
        std::unordered_map<uint32_t, uint32_t> m_licences;  // what a trainer teaches for flying on a continent: level by spell
        std::vector<RidingRank> m_ridingRanks;      // by step
        std::unordered_map<uint32_t, uint32_t> m_bags;  // bags of the vendors: slots by item entry

        std::atomic<uint64_t> m_mounted = 0;
        std::atomic<uint64_t> m_bagsWorn = 0;
        std::atomic<uint64_t> m_repairTrips = 0;
        std::atomic<uint64_t> m_hearthstones = 0;
        std::atomic<uint64_t> m_banked = 0;
        std::atomic<uint64_t> m_unbanked = 0;
    };
}

#define sBotUpkeep Bots::BotUpkeep::getInstance()
