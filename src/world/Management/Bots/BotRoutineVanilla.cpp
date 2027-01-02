/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotRoutine.hpp"

#include "Objects/Units/Creatures/Summons/SummonDefines.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Spell/Definitions/PowerType.hpp"

#include <array>

// The routines of 1.12, see BotRoutine.hpp.

using namespace Bots;

namespace
{
    // Arms, in battle stance
    constexpr std::array warriorDamage
    {
        use(2687).onSelf().lowPower(30).healthy(60), // Bloodrage
        use(7384),                                   // Overpower
        use(5308).below(20),                         // Execute
        use(12292).onSelf().enemies(2),              // Sweeping Strikes
        use(12294),                                  // Mortal Strike
        use(6343).keepShared().enemies(3),           // Thunder Clap
        use(845).enemies(2).power(35),               // Cleave
        use(772).keep().above(40),                   // Rend
        use(1464).power(60),                         // Slam
        use(78).power(35),                           // Heroic Strike
    };

    // Protection
    constexpr std::array warriorTank
    {
        use(2687).onSelf().lowPower(30).healthy(60), // Bloodrage
        use(23922),                                  // Shield Slam
        use(6572),                                   // Revenge
        use(2565).onSelf().hurt(80),                 // Shield Block
        use(1160).keepShared(),                      // Demoralizing Shout
        use(7386).keepShared(5),                     // Sunder Armor
        use(845).enemies(2).power(45),               // Cleave
        use(78).power(50),                           // Heroic Strike
        use(7386).power(30),                         // Sunder Armor
    };

    // Retribution
    constexpr std::array paladinDamage
    {
        use(20375).keepSelf(),                    // Seal of Command
        use(21084).keepSelf().unlessKnown(20375), // Seal of Righteousness
        use(24275).below(20),                     // Hammer of Wrath
        use(20271),                               // Judgement
        use(26573).enemies(2).power(40),          // Consecration
        use(879),                                 // Exorcism
    };

    // Protection
    constexpr std::array paladinTank
    {
        use(20925).keepSelf(), // Holy Shield
        use(21084).keepSelf(), // Seal of Righteousness
        use(26573),            // Consecration
        use(20271),            // Judgement
        use(879),              // Exorcism
    };

    // Holy
    constexpr std::array paladinHealer
    {
        use(21084).keepSelf().power(60), // Seal of Righteousness
        use(20271).power(60),            // Judgement
    };

    // Marksmanship
    constexpr std::array hunterDamage
    {
        use(1130).keepShared().strong(), // Hunter's Mark
        use(3045).onSelf().strong(),     // Rapid Fire
        use(1510).enemies(4),            // Volley
        use(1978).keep(),                // Serpent Sting
        use(19434),                      // Aimed Shot
        use(2643),                       // Multi-Shot
        use(3044).power(40),             // Arcane Shot
        use(1495),                       // Mongoose Bite
        use(2973),                       // Raptor Strike
    };

    // Combat
    constexpr std::array rogueDamage
    {
        use(13877).onSelf().enemies(2),               // Blade Flurry
        use(13750).onSelf().strong().lowPower(40),    // Adrenaline Rush
        use(5171).keepSelf().combo(2).above(35),      // Slice and Dice
        use(1943).keep().combo(5).strong().above(40), // Rupture
        use(2098).combo(4),                           // Eviscerate
        use(2098).combo(2).below(25),                 // Eviscerate
        use(14251),                                   // Riposte
        use(1752),                                    // Sinister Strike
    };

    // Shadow
    constexpr std::array priestDamage
    {
        use(589).keep(),                      // Shadow Word: Pain
        use(15286).keep().strong(),           // Vampiric Embrace
        use(2944).keep().strong(),            // Devouring Plague
        use(8092),                            // Mind Blast
        use(15407),                           // Mind Flay
        use(14914).keep().unlessKnown(15473), // Holy Fire
        use(585).unlessKnown(15407),          // Smite
    };

    // Holy
    constexpr std::array priestHealer
    {
        use(589).keep().strong(), // Shadow Word: Pain
        use(14914).keep(),        // Holy Fire
        use(585),                 // Smite
    };

    // Elemental
    constexpr std::array shamanDamage
    {
        use(3599).totem(SUMMON_SLOT_TOTEM_FIRE).strong(), // Searing Totem
        use(8050).keep().strong(),                        // Flame Shock
        use(17364),                                       // Stormstrike
        use(421).enemies(2),                              // Chain Lightning
        use(421).strong(),                                // Chain Lightning
        use(8042),                                        // Earth Shock
        use(403),                                         // Lightning Bolt
    };

    // Restoration
    constexpr std::array shamanHealer
    {
        use(5675).totem(SUMMON_SLOT_TOTEM_WATER).strong(), // Mana Spring Totem
        use(8050).keep().strong(),                         // Flame Shock
        use(403),                                          // Lightning Bolt
    };

    // Frost
    constexpr std::array mageDamage
    {
        use(10).enemies(4),        // Blizzard
        use(120).enemies(3),       // Cone of Cold
        use(1449).enemies(3),      // Arcane Explosion
        use(2136).below(15),       // Fire Blast
        use(116),                  // Frostbolt
        use(133).unlessKnown(116), // Fireball
        use(2136),                 // Fire Blast
    };

    // Affliction
    constexpr std::array warlockDamage
    {
        use(1454).onSelf().lowPower(25).healthy(60), // Life Tap
        use(6789).hurt(40),                          // Death Coil
        use(5740).enemies(4),                        // Rain of Fire
        use(980).keep(),                             // Curse of Agony
        use(172).keep(),                             // Corruption
        use(18265).keep().strong(),                  // Siphon Life
        use(348).keep(),                             // Immolate
        use(689).hurt(60),                           // Drain Life
        use(686),                                    // Shadow Bolt
    };

    // Balance
    constexpr std::array druidDamage
    {
        use(770).keepShared().strong(), // Faerie Fire
        use(16914).enemies(4),          // Hurricane
        use(5570).keep(),               // Insect Swarm
        use(8921).keep(),               // Moonfire
        use(2912).strong(),             // Starfire
        use(5176),                      // Wrath
    };

    // Feral Combat, as a bear
    constexpr std::array druidTank
    {
        use(5229).onSelf().lowPower(20).healthy(60), // Enrage
        use(16857).keepShared(),                     // Faerie Fire (Feral)
        use(99).keepShared(),                        // Demoralizing Roar
        use(779).enemies(2),                         // Swipe
        use(6807),                                   // Maul
        use(779).power(60),                          // Swipe
    };

    // Restoration
    constexpr std::array druidHealer
    {
        use(8921).keep(), // Moonfire
        use(5176),        // Wrath
    };

    constexpr std::array routines
    {
        Routine{ WARRIOR, CombatRole::Damage, warriorDamage },
        Routine{ WARRIOR, CombatRole::Tank, warriorTank },
        Routine{ PALADIN, CombatRole::Damage, paladinDamage },
        Routine{ PALADIN, CombatRole::Tank, paladinTank },
        Routine{ PALADIN, CombatRole::Healer, paladinHealer },
        Routine{ HUNTER, CombatRole::Damage, hunterDamage },
        Routine{ ROGUE, CombatRole::Damage, rogueDamage },
        Routine{ PRIEST, CombatRole::Damage, priestDamage },
        Routine{ PRIEST, CombatRole::Healer, priestHealer },
        Routine{ SHAMAN, CombatRole::Damage, shamanDamage },
        Routine{ SHAMAN, CombatRole::Healer, shamanHealer },
        Routine{ MAGE, CombatRole::Damage, mageDamage },
        Routine{ WARLOCK, CombatRole::Damage, warlockDamage },
        Routine{ DRUID, CombatRole::Damage, druidDamage },
        Routine{ DRUID, CombatRole::Tank, druidTank },
        Routine{ DRUID, CombatRole::Healer, druidHealer },
    };
}

std::span<Routine const> Bots::getVanillaRoutines()
{
    return routines;
}
