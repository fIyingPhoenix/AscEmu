/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>

class Player;
class Group;
struct LfgProposal;

//////////////////////////////////////////////////////////////////////////////////////////
// The test bots in the dungeon finder
//
// A share of the bots that hunt alone queues for the random dungeon of its level, the way a
// player does: through the functions of the dungeon finder that the packets of a client
// end in. The bot picks a role its class can fill, goes on hunting while it waits, accepts
// the group that is offered after a moment, is taken into the dungeon by the finder and
// plays it there with the code of the dungeon parties: for that its plan is exchanged for
// the plan of a dungeon party, and it gets its old plan back when it leaves.
//
// The group can have players in it. A player who is the tank or the leader of the group is
// followed and helped, otherwise the tank of the bots goes first.
//
// The finder is used on the thread of the map of the bot, like the packet handlers of a
// player. Only the offer of a group comes from another thread, it is left in two atomic
// fields of the state of the bot.
//
// The dungeon finder of 3.x only: the queue of the core is written for its dungeon data.

namespace Bots
{
    struct BotState;

    /// where a bot is in the dungeon finder (BotState::finderStage)
    enum class FinderStage : uint8_t
    {
        None,       // does not use it
        Queued,     // waits in the queue
        Proposal,   // a group is offered, the bot has not answered yet
        Answered,   // waits for the others
        Entering,   // in the group, on the way into the dungeon
        Inside      // plays the dungeon
    };

    struct FinderTotals
    {
        uint64_t joins = 0;         // times a bot joined the queue
        uint64_t groups = 0;        // groups with bots that the finder formed
        uint64_t dungeons = 0;      // dungeons that such a group finished
        uint64_t cleared = 0;       // dungeons such a group went through to the end without the reward of the finder
        uint32_t queued = 0;        // bots that wait in the queue right now

        // the way of a bot from the offer of a group into its dungeon and out again
        uint64_t accepted = 0;      // offers a bot said yes to
        uint64_t grouped = 0;       // bots that were in a group the finder made
        uint64_t entered = 0;       // ... that came into its dungeon
        uint64_t notTakenIn = 0;    // ... that did not get in and left the group
        uint64_t leftTime = 0;      // bots that left a dungeon: it took too long
        uint64_t leftIdle = 0;      // ... nothing was fought for minutes
        uint64_t leftGroup = 0;     // ... the group was gone or too small
    };

    class BotDungeonFinder
    {
    private:
        BotDungeonFinder() = default;
        ~BotDungeonFinder() = default;

    public:
        static BotDungeonFinder& getInstance();

        BotDungeonFinder(BotDungeonFinder&&) = delete;
        BotDungeonFinder(BotDungeonFinder const&) = delete;
        BotDungeonFinder& operator=(BotDungeonFinder&&) = delete;
        BotDungeonFinder& operator=(BotDungeonFinder const&) = delete;

        /// Map thread, once per decision of a bot that is alive. True: the bot does nothing
        /// else in this decision.
        bool step(Player& bot, BotState& state, uint32_t thinkTime);

        /// the bot plays a dungeon of the finder
        [[nodiscard]] static bool isInside(BotState const& state);

        /// Map thread: role, tank and members of the party from the group of the finder,
        /// and who the bot follows (the leader of its plan). True: the bot has the lowest
        /// guid of the bots of the group.
        bool applyRoles(Player& bot, BotState& state) const;

        /// Map thread: the bot gives up the dungeon of the finder it plays, it leaves its
        /// group and the dungeon like at the end of its time there.
        void abandon(Player& bot, BotState& state);

        /// The group has been everywhere in its dungeon and killed a boss, and the finder has
        /// not called it finished. Called by the one who goes first, once. (map thread)
        void countCleared();

        /// Any thread: a group is offered to a bot, or the offer has changed. What the
        /// packet of the proposal is for a client.
        void onProposal(BotState& state, uint32_t proposalId, LfgProposal const& proposal) const;

        /// World thread: the bot is in the queue or in a dungeon, its play session does
        /// not end now.
        [[nodiscard]] bool isBusy(uint32_t guidLow) const;

        [[nodiscard]] FinderTotals getTotals() const;

    private:
        /// a bot that waits for a group or plays a dungeon
        struct Seat
        {
            uint32_t key = 0;       // levels and side
            uint8_t role = 0;       // role of the finder
            bool inside = false;    // has a group
            uint32_t seen = 0;      // unix time of the last sign of life
        };

        [[nodiscard]] bool isUsable() const;
        [[nodiscard]] bool isChosen(uint32_t guidLow) const;

        void lookAround(Player& bot, BotState& state);
        void stepQueued(Player& bot, BotState& state);
        void stepProposal(Player& bot, BotState& state);
        void stepAnswered(Player& bot, BotState& state);
        bool stepEntering(Player& bot, BotState& state);
        void stepInside(Player& bot, BotState& state);
        bool stepLeaving(Player& bot, BotState& state, uint32_t thinkTime);

        void enterDungeon(Player& bot, BotState& state);
        void leaveDungeon(Player& bot, BotState& state);
        void giveUp(Player& bot, BotState& state, bool leaveGroupToo);
        void leaveGroup(Player& bot, Group& group) const;
        void queueExit(Player& bot, BotState const& state, bool withFinder) const;

        uint8_t takeSeat(uint32_t guidLow, uint32_t key, bool canTank, bool canHeal);
        void touchSeat(uint32_t guidLow, bool inside);
        void dropSeat(uint32_t guidLow);

        mutable std::mutex m_seatMutex;                 // m_seats. Nothing else is locked while it is held.
        std::unordered_map<uint32_t, Seat> m_seats;     // by the low guid of the bot

        std::atomic<uint64_t> m_joins = 0;
        std::atomic<uint64_t> m_groups = 0;
        std::atomic<uint64_t> m_dungeons = 0;
        std::atomic<uint64_t> m_cleared = 0;
        std::atomic<uint64_t> m_accepted = 0;
        std::atomic<uint64_t> m_grouped = 0;
        std::atomic<uint64_t> m_entered = 0;
        std::atomic<uint64_t> m_notTakenIn = 0;
        std::atomic<uint64_t> m_leftTime = 0;
        std::atomic<uint64_t> m_leftIdle = 0;
        std::atomic<uint64_t> m_leftGroup = 0;
    };
}

#define sBotDungeonFinder Bots::BotDungeonFinder::getInstance()
