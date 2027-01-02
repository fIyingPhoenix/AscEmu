/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <cstdint>

class Creature;
class GameObject;
class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// What a group does when a dungeon does not go on by itself
//
// Some bosses only come, and some doors only open, after somebody has talked to a creature or
// pressed a button. A group that has a boss left and nowhere to go to walks to the nearest of
// them, uses it once, and then looks again at the places that had no way or no boss. When the
// creature sets out after the talk the group stays with it.
namespace Bots
{
    struct BotState;
    struct DungeonRoute;

    /// As a task of the map: the bot talks to the creature and says the first thing it can, until
    /// there is nothing more to say. False: it had nothing to choose.
    bool talkTo(Player& bot, Creature& creature);

    /// part of the state of the one who goes first. Times are ms times, 0: none
    struct DungeonEventState
    {
        std::array<uint64_t, 2> used{};     // the levers and talkers of this visit it is done with, one bit each
        uint16_t target = 0xFFFF;           // the one it walks to
        uint8_t uses = 0;
        uint32_t targetUntil = 0;
        uint32_t waitUntil = 0;             // it looks what has come of it
        uint64_t escortGuid = 0;            // a creature that may set out, or is on its way
        LocationVector escortPlace;         // where it was seen last
        uint32_t escortMovedAt = 0;
    };

    struct DungeonEventTotals
    {
        uint64_t pressed = 0;
        uint64_t talked = 0;
        uint64_t escorts = 0;       // creatures that set out after a talk
    };

    class BotDungeonEvent
    {
        BotDungeonEvent() = default;
        ~BotDungeonEvent() = default;

    public:
        static BotDungeonEvent& getInstance();

        BotDungeonEvent(BotDungeonEvent const&) = delete;
        BotDungeonEvent(BotDungeonEvent&&) = delete;
        BotDungeonEvent& operator=(BotDungeonEvent const&) = delete;
        BotDungeonEvent& operator=(BotDungeonEvent&&) = delete;

        /// Map thread, in the update of the one who goes first, with nothing to fight. True: it
        /// stays with a creature that is on its way, or waits for what it has set off.
        bool follow(Player& bot, BotState& state, DungeonRoute const* route);

        /// A boss is still to come, and there is something in this dungeon the group has not used.
        [[nodiscard]] bool hasWork(BotState const& state, DungeonRoute const& route) const;

        /// ... and nowhere left to go to. True: it goes to something it can use.
        bool step(Player& bot, BotState& state, DungeonRoute const& route);

        [[nodiscard]] DungeonEventTotals getTotals() const;

    private:
        void queueUse(Player& bot, uint32_t entry, LocationVector const& place, bool isObject);
        void press(Player& bot, GameObject& object);

        std::atomic<uint64_t> m_pressed = 0;
        std::atomic<uint64_t> m_talked = 0;
        std::atomic<uint64_t> m_escorts = 0;
    };
}

#define sBotDungeonEvent Bots::BotDungeonEvent::getInstance()
