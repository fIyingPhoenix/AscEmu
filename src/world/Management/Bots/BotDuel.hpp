/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <atomic>
#include <cstdint>

class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// Duels of the bots
//
// A bot that is challenged and has nothing better to do accepts after a moment (the
// challenge comes through its inbox, see BotSocial.hpp), stands and faces its opponent while
// the seconds are counted, and fights with everything it knows until the core ends the duel.
// When BotDuel.Challenge is on, a bot that stands around challenges another one now and then.
//
// Everything runs on the thread of the map of the bot.

namespace Bots
{
    struct BotState;

    /// the part of the state of a bot that belongs to its duels. Times are ms times, 0: none
    struct DuelState
    {
        uint64_t opponentGuid = 0;      // who it fights
        uint32_t askedAt = 0;           // it has challenged somebody
        uint32_t challengeAt = 0;       // it looks for somebody to challenge
    };

    struct DuelTotals
    {
        uint64_t accepted = 0;
        uint64_t declined = 0;
        uint64_t challenges = 0;        // challenges of bots
    };

    class BotDuel
    {
    public:
        static BotDuel& getInstance();

        /// A challenge lies before the bot: accepts or declines it.
        void answer(Player& bot, BotState& state);

        /// One step of a duel. True: the bot is in one and does nothing else.
        bool step(Player& bot, BotState& state);

        /// A bot that stands around may challenge somebody next to it. True: it did.
        bool challengeStep(Player& bot, BotState& state);

        [[nodiscard]] DuelTotals getTotals() const;

    private:
        std::atomic<uint64_t> m_accepted = 0;
        std::atomic<uint64_t> m_declined = 0;
        std::atomic<uint64_t> m_challenges = 0;
    };
}

#define sBotDuel Bots::BotDuel::getInstance()
