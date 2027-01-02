/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>

class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// Bots in the water
//
// The client of a player tells the server that the player swims, and how deep. A bot has no
// client: here it is looked at where the bot is. In deep water it swims with the speed of a
// swimmer, its head above the water, and dives only to what lies below. Under water its breath
// runs out like that of a player, it comes up for air in time.
//
// Runs on the thread of the map of the bot.

namespace Bots
{
    struct BotState;

    /// the part of the state of a bot that belongs to the water
    struct SwimState
    {
        bool isSwimming = false;
        bool isSurfacing = false;       // comes up, or gets its breath back
        bool hasAir = false;
        LocationVector air;             // where it last had its head above the water
    };

    struct SwimTotals
    {
        uint64_t swims = 0;             // times a bot went into deep water
        uint64_t dives = 0;             // ... had its head below it
        uint64_t surfaced = 0;          // ... came up because its breath ran out
    };

    class BotSwim
    {
    public:
        static BotSwim& getInstance();

        /// At every decision. True: the bot comes up for air, nothing else is decided.
        bool step(Player& bot, BotState& state);

        [[nodiscard]] static bool isSwimming(Player const& bot);

        /// One stretch through the water towards a place. False: something is in the way, or it
        /// is too deep for its breath.
        static bool swimToward(Player& bot, LocationVector const& place, uint32_t moveId);

        /// Nothing stands between the bot and a place in the water around it.
        [[nodiscard]] static bool isWayClear(Player& bot, LocationVector const& place);

        [[nodiscard]] SwimTotals getTotals() const;

    private:
        std::atomic<uint64_t> m_swims = 0;
        std::atomic<uint64_t> m_dives = 0;
        std::atomic<uint64_t> m_surfaced = 0;
    };
}

#define sBotSwim Bots::BotSwim::getInstance()
