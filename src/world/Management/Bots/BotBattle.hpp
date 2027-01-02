/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

class Battleground;
class GameObject;
class Player;
class SpellInfo;

//////////////////////////////////////////////////////////////////////////////////////////
// What a bot does in a battleground besides fighting
//
// - Flags: some bots fetch the flag of the other side, some guard the own one, the others
//   stay with the one that carries it. A dropped flag near them is picked up or returned, the
//   carrier of the other side is hunted, and the own carrier goes home without a fight.
// - Bases: two of three bots take the banners and towers the other side holds, the others
//   guard those of their own side. A banner is opened with the spell a client casts on it.
// - The marks on the ground (the place a flag is brought to, the runes) are reported to the
//   battleground when a bot steps on them, as a client does.
// - The bots queue for the battleground a player of their levels waits for.
//
// Nothing here knows a battleground by its number: flags, banners and towers are told apart by
// the type of the object, its lock and its faction. Runs on the thread of the map of the bot.

namespace Bots
{
    struct BotState;

    enum class BattleGoal : uint8_t
    {
        None,
        Place,      ///< goes there and stays around it
        Use,        ///< opens a banner, takes a flag
        Hunt,       ///< an enemy, wherever it is
        Escort,     ///< stays with somebody of its side
        Carry       ///< brings a flag home
    };

    /// the part of the state of a bot that belongs to the battleground. Times are ms times, 0: none
    struct BattleState
    {
        BattleGoal goal = BattleGoal::None;
        uint64_t guid = 0;                  // the object or the player of the goal
        LocationVector place;
        float radius = 5.0f;
        uint32_t lookAt = 0;                // the next look at what there is to do

        uint32_t useAt = 0;                 // the next try to use the object
        uint8_t uses = 0;                   // tries at this object
        bool isOnMark = false;              // stands on one that was reported
        uint32_t reportAt = 0;              // ... and when that is done again
        uint32_t queuedType = 0;            // the battleground it waits for
        uint32_t teamAt = 0;                // healer: the next look at who is around it
    };

    struct BattleTotals
    {
        uint64_t banners = 0;               // opened banners and flags with a lock
        uint64_t flags = 0;                 // flags clicked, on their stand or on the ground
        uint64_t brought = 0;               // times a carrier stood at the place for its flag
    };

    class BotBattle
    {
    public:
        static BotBattle& getInstance();

        /// World thread, once, after the client files are read.
        void build();

        /// This player heals its side in a battleground: a share of those whose class can.
        [[nodiscard]] static bool isHealer(Player const& bot);

        /// Who is around a healer, in the place of the members of a party.
        static void gatherTeam(Player& bot, BotState& state);

        /// The battleground a bot queues for: the one a player of its levels waits for, else one
        /// that changes every twenty minutes. 0: this build has none.
        [[nodiscard]] uint32_t pickType(Player& bot);

        /// The bot waits in another queue than a player of its levels.
        [[nodiscard]] bool isQueueWrong(Player& bot, BotState const& state);

        /// A player is in this battleground, the bots do not leave it before its end.
        [[nodiscard]] static bool isWatched(Player& bot);

        /// One step in a battleground that runs.
        void step(Player& bot, BotState& state, Battleground& battleground);

        [[nodiscard]] BattleTotals getTotals() const;

    private:
        struct Mark
        {
            uint32_t id = 0;
            LocationVector place;
            float radius = 0.0f;
        };

        /// what the players of a range of levels wait for, looked up now and then
        struct Demand
        {
            uint32_t type = 0;
            uint32_t nextLook = 0;
        };

        [[nodiscard]] uint32_t wantedByPlayers(Player& bot);
        void look(Player& bot, BotState& state, Battleground& battleground);
        void lookForBase(Player& bot, BattleState& battle, Battleground& battleground, std::vector<GameObject*> const& objects) const;
        bool lookForFlag(Player& bot, BattleState& battle, Battleground& battleground, std::vector<GameObject*> const& objects);
        void reportMarks(Player& bot, BattleState& battle, bool isCarrier);
        void use(Player& bot, BotState& state, GameObject& object);
        static void moveTo(Player& bot, BotState& state, LocationVector const& place, bool mayRide);

        [[nodiscard]] LocationVector homeOf(Player& bot, Battleground& battleground, uint32_t team) const;

        // written once by build, then only read
        std::unordered_map<uint32_t, std::vector<Mark>> m_marks;    // by map
        SpellInfo const* m_openSpell = nullptr;

        mutable std::mutex m_mutex;                                 // the two below. Leaf.
        std::unordered_map<uint32_t, Demand> m_demand;              // by group of levels
        std::unordered_map<uint32_t, std::array<LocationVector, 2>> m_stands;   // where the flag of a team stands, by map

        std::atomic<uint64_t> m_banners = 0;
        std::atomic<uint64_t> m_flags = 0;
        std::atomic<uint64_t> m_brought = 0;
    };
}

#define sBotBattle Bots::BotBattle::getInstance()
