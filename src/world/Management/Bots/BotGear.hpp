/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotCombat.hpp"

#include <cstdint>

class Item;
class Player;
struct ItemProperties;

//////////////////////////////////////////////////////////////////////////////////////////
// Gear of the bots
//
// A bot looks at what it finds the way a player does: an item gets a score for the class
// and the role of the bot, and what scores higher than the item worn in its place is put on.
//
// The score is the sum of the stats of the item, each with a weight for the way the bot
// fights (strength for a warrior, spell power for a mage, stamina and armor for a tank),
// its armor, and for who hits with a weapon the damage per second of it. Armor of a lighter
// kind than the bot may wear counts less. The item level decides between two items that
// are worth the same.
//
// Only the bot itself is touched, on the thread that updates it.

namespace Bots
{
    /// What an item is worth in an equipment slot to a character of that class in that role,
    /// 0: nothing. `heaviestArmor`: the heaviest kind of armor the character wears (an item
    /// sub class). Whether the character may wear the item is not looked at. Any thread.
    [[nodiscard]] float gearScore(uint8_t classId, CombatRole role, uint32_t heaviestArmor, ItemProperties const& properties, int8_t slot);

    /// The item is better than what the bot wears in one of its places, and the bot may wear it.
    [[nodiscard]] bool isGearUpgrade(Player& bot, CombatRole role, ItemProperties const& properties);

    /// Puts on every item of the backpack that is better than the item worn in its place.
    /// Nothing happens in a fight or when the bot is dead. Returns the number of items put on.
    uint32_t upgradeGear(Player& bot, CombatRole role);

    /// What the bot answers when its party rolls for the item (a LootRollType): need for
    /// what makes it stronger when `needOnUpgrades` is set, else greed.
    [[nodiscard]] uint8_t lootRollChoice(Player& bot, CombatRole role, ItemProperties const& properties, bool needOnUpgrades);
}
