/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotCombat.hpp"

#include <cstdint>

class Player;

// A bot has the talents of its class and role, so that it knows the strikes its routine is
// built around (Mortal Strike, Shadowform, Mangle). See BotRoutine.hpp.
//
// Up to Cataclysm it spends its points in one tree, and learns it anew when its role changes.
// From Pandaria on a class has specializations: the bot chooses the one of its role once and
// learns the attacks of its routine, which the class trainers do not teach.

namespace Bots
{
    struct BotState;

    class BotTalents
    {
    public:
        static BotTalents& getInstance();

        /// out of a fight: learns what the level and the role of the bot allow
        void update(Player& bot, BotState& state) const;

    private:
        BotTalents() = default;
        ~BotTalents() = default;

    public:
        BotTalents(BotTalents const&) = delete;
        BotTalents& operator=(BotTalents const&) = delete;
    };
}

#define sBotTalents Bots::BotTalents::getInstance()
