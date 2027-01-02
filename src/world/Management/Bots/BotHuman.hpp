/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <atomic>
#include <cstdint>
#include <string>

class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// The small things that make a bot look like somebody at a keyboard
//
// It does not act in the same instant in which its enemy falls, it takes a break now and
// then, it answers the emote of a player, and in the group of a player it says hello, thanks
// and goodbye.
//
// What a player does arrives through the inbox of the bot, see BotSocial.hpp. Everything here
// runs on the thread of the map of the bot.

namespace Bots
{
    struct BotState;

    /// what a bot says in its group
    enum class PartyLine : uint8_t
    {
        Greeting,
        Farewell,
        Thanks,
        Welcome     ///< the answer to a thank you
    };

    /// the part of the state of a bot that belongs to this. Times are ms times, 0: none
    struct HumanState
    {
        bool hasFought = false;         // it was in a fight at its last look
        bool isDancing = false;         // it dances with a player
        uint32_t pauseUntil = 0;        // it does nothing until then
        uint32_t breakUntil = 0;        // its break lasts until then
        uint32_t nextBreakAt = 0;       // the next one is due
        uint32_t quietUntil = 0;        // it says nothing in its group until then
    };

    struct HumanTotals
    {
        uint64_t breaks = 0;
        uint64_t emotes = 0;            // emotes of players that were answered
        uint64_t partyLines = 0;        // lines said in a group with a player
    };

    class BotHuman
    {
    public:
        static BotHuman& getInstance();

        /// The moment after a fight. True: the bot does nothing in this step.
        bool pauseStep(Player& bot, BotState& state);

        /// The break of a bot that hunts alone. True: it takes one.
        bool breakStep(Player& bot, BotState& state);

        /// The emote a polite player answers with, 0: none.
        [[nodiscard]] static uint32_t answerTo(uint32_t textEmote);

        /// Answers the emote of a player: turns to the player and does `textEmote`.
        void emoteBack(Player& bot, BotState& state, Player& player, uint32_t textEmote);

        /// What others see of an emote of a player. False: this client does not have it.
        static bool showEmote(Player& bot, std::string const& targetName, uint64_t targetGuid, uint32_t textEmote);

        /// A line in the group of the bot, said at once. Only when a player is there to read it
        /// and with a chance of `percent`.
        void say(Player& bot, BotState& state, PartyLine line, uint32_t percent);

        /// True when `text` is a greeting or a thank you, `line` is what is said back.
        [[nodiscard]] static bool findAnswer(std::string const& text, PartyLine& line);

        [[nodiscard]] HumanTotals getTotals() const;

    private:
        std::atomic<uint64_t> m_breaks = 0;
        std::atomic<uint64_t> m_emotes = 0;
        std::atomic<uint64_t> m_partyLines = 0;
    };
}

#define sBotHuman Bots::BotHuman::getInstance()
