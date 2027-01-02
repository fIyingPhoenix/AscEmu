/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotRoutine.hpp"

#include "Objects/Units/Creatures/Summons/SummonDefines.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Spell/Definitions/PowerType.hpp"

#include <array>

// The routines of 4.3.4, see BotRoutine.hpp.

using namespace Bots;

namespace
{
    // Arms, in battle stance
    constexpr std::array warriorDamage
    {
        use(34428).hurt(85),            // Victory Rush
        use(12328).onSelf().enemies(2), // Sweeping Strikes
        use(46924).onSelf().enemies(3), // Bladestorm
        use(772).keep().above(25),      // Rend
        use(86346).keep(),              // Colossus Smash
        use(12294),                     // Mortal Strike
        use(5308).below(20),            // Execute
        use(7384),                      // Overpower
        use(6343).enemies(3),           // Thunder Clap
        use(845).enemies(2).power(50),  // Cleave
        use(1464).power(30),            // Slam
        use(88161).unlessKnown(12294),  // Strike
        use(78).power(65),              // Heroic Strike
    };

    // Protection
    constexpr std::array warriorTank
    {
        use(2565).onSelf().hurt(85),                // Shield Block
        use(46968).enemies(2),                      // Shockwave
        use(772).keep(),                            // Rend
        use(6343).enemies(2),                       // Thunder Clap
        use(23922),                                 // Shield Slam
        use(6572),                                  // Revenge
        use(6343).keepShared(),                     // Thunder Clap
        use(1160).keepShared(),                     // Demoralizing Shout
        use(12809),                                 // Concussion Blow
        use(20243),                                 // Devastate
        use(7386).keepShared(3).unlessKnown(20243), // Sunder Armor
        use(88161).unlessKnown(23922),              // Strike
        use(845).enemies(2).power(50),              // Cleave
        use(78).power(60),                          // Heroic Strike
    };

    // Retribution
    constexpr std::array paladinDamage
    {
        use(31801).keepSelf(),                                    // Seal of Truth
        use(20154).keepSelf().unlessKnown(31801),                 // Seal of Righteousness
        use(84963).keepSelf().resource(POWER_TYPE_HOLY_POWER, 3), // Inquisition
        use(85256).resource(POWER_TYPE_HOLY_POWER, 3),            // Templar's Verdict
        use(24275).below(20),                                     // Hammer of Wrath
        use(879).proc(59578),                                     // Exorcism
        use(53385).enemies(4),                                    // Divine Storm
        use(35395),                                               // Crusader Strike
        use(20271),                                               // Judgement
        use(2812),                                                // Holy Wrath
        use(26573).enemies(2).power(60),                          // Consecration
        use(879).unlessKnown(85256),                              // Exorcism
    };

    // Protection
    constexpr std::array paladinTank
    {
        use(20165).keepSelf(),                         // Seal of Insight
        use(20154).keepSelf().unlessKnown(20165),      // Seal of Righteousness
        use(20925).onSelf(),                           // Holy Shield
        use(53600).resource(POWER_TYPE_HOLY_POWER, 3), // Shield of the Righteous
        use(53595).enemies(2),                         // Hammer of the Righteous
        use(35395),                                    // Crusader Strike
        use(31935),                                    // Avenger's Shield
        use(20271),                                    // Judgement
        use(26573),                                    // Consecration
        use(2812),                                     // Holy Wrath
    };

    // Holy
    constexpr std::array paladinHealer
    {
        use(20165).keepSelf(), // Seal of Insight
        use(20271),            // Judgement
    };

    // Marksmanship
    constexpr std::array hunterDamage
    {
        use(1130).keepShared().strong(), // Hunter's Mark
        use(3045).onSelf().strong(),     // Rapid Fire
        use(53351).below(20),            // Kill Shot
        use(2643).enemies(3),            // Multi-Shot
        use(1978).keep(),                // Serpent Sting
        use(53209),                      // Chimera Shot
        use(19434).power(60).above(80),  // Aimed Shot
        use(3044).power(60),             // Arcane Shot
        use(56641),                      // Steady Shot
        use(2973),                       // Raptor Strike
    };

    // Combat
    constexpr std::array rogueDamage
    {
        use(13877).onSelf().enemies(2),               // Blade Flurry
        use(51690).strong().lowPower(50),             // Killing Spree
        use(13750).onSelf().strong().lowPower(40),    // Adrenaline Rush
        use(5171).keepSelf().combo(2).above(35),      // Slice and Dice
        use(51723).enemies(5),                        // Fan of Knives
        use(1943).keep().combo(5).strong().above(40), // Rupture
        use(2098).combo(5),                           // Eviscerate
        use(2098).combo(2).below(25),                 // Eviscerate
        use(84617).keep(),                            // Revealing Strike
        use(1752),                                    // Sinister Strike
    };

    // Shadow
    constexpr std::array priestDamage
    {
        use(34433).strong(),                  // Shadowfiend
        use(48045).enemies(4),                // Mind Sear
        use(34914).keep(),                    // Vampiric Touch
        use(2944).keep(),                     // Devouring Plague
        use(589).keep(),                      // Shadow Word: Pain
        use(8092),                            // Mind Blast
        use(32379).below(25).healthy(50),     // Shadow Word: Death
        use(15407),                           // Mind Flay
        use(14914).keep().unlessKnown(15473), // Holy Fire
        use(585).unlessKnown(15407),          // Smite
    };

    // Holy
    constexpr std::array priestHealer
    {
        use(34433).strong().lowPower(60), // Shadowfiend
        use(14914).keep(),                // Holy Fire
        use(589).keep().strong(),         // Shadow Word: Pain
        use(585),                         // Smite
    };

    // Frost, two-handed
    constexpr std::array deathKnightDamage
    {
        use(51271).onSelf().strong(),                 // Pillar of Frost
        use(77575).keep(1, 55095),                    // Outbreak
        use(49184).keep(1, 55095),                    // Howling Blast
        use(45477).keep(1, 55095).unlessKnown(49184), // Icy Touch
        use(45462).keep(1, 55078),                    // Plague Strike
        use(49184).enemies(2),                        // Howling Blast
        use(49020).proc(51124),                       // Obliterate
        use(49184).proc(59052),                       // Howling Blast
        use(49143).power(75),                         // Frost Strike
        use(49020),                                   // Obliterate
        use(49143),                                   // Frost Strike
        use(47541).unlessKnown(49143),                // Death Coil
        use(45902),                                   // Blood Strike
    };

    // Blood
    constexpr std::array deathKnightTank
    {
        use(77575).keep(1, 55095),     // Outbreak
        use(45477).keep(1, 55095),     // Icy Touch
        use(45462).keep(1, 55078),     // Plague Strike
        use(43265).enemies(2),         // Death and Decay
        use(49998),                    // Death Strike
        use(48721).enemies(3),         // Blood Boil
        use(56815),                    // Rune Strike
        use(55050),                    // Heart Strike
        use(45902).unlessKnown(55050), // Blood Strike
        use(47541).power(60),          // Death Coil
    };

    // Elemental
    constexpr std::array shamanDamage
    {
        use(3599).totem(SUMMON_SLOT_TOTEM_FIRE).strong(), // Searing Totem
        use(61882).enemies(4),                            // Earthquake
        use(8050).keep(),                                 // Flame Shock
        use(51505),                                       // Lava Burst
        use(8042).proc(324, 7),                           // Earth Shock
        use(421).enemies(2),                              // Chain Lightning
        use(51490).lowPower(40),                          // Thunderstorm
        use(73899),                                       // Primal Strike
        use(403),                                         // Lightning Bolt
        use(8042).unlessKnown(51505),                     // Earth Shock
    };

    // Restoration
    constexpr std::array shamanHealer
    {
        use(5675).totem(SUMMON_SLOT_TOTEM_WATER).strong(), // Mana Spring Totem
        use(8050).keep().strong(),                         // Flame Shock
        use(51505),                                        // Lava Burst
        use(403),                                          // Lightning Bolt
    };

    // Frost
    constexpr std::array mageDamage
    {
        use(82731).strong(),       // Flame Orb
        use(10).enemies(4),        // Blizzard
        use(120).enemies(3),       // Cone of Cold
        use(1449).enemies(3),      // Arcane Explosion
        use(44572).proc(44544),    // Deep Freeze
        use(44614).proc(57761),    // Frostfire Bolt
        use(30455).proc(44544),    // Ice Lance
        use(2136).below(10),       // Fire Blast
        use(116),                  // Frostbolt
        use(133).unlessKnown(116), // Fireball
        use(2136),                 // Fire Blast
        use(30455),                // Ice Lance
    };

    // Affliction
    constexpr std::array warlockDamage
    {
        use(1454).onSelf().lowPower(25).healthy(60), // Life Tap
        use(6789).hurt(40),                          // Death Coil
        use(1490).keepShared().strong(),             // Curse of the Elements
        use(27243).keep().enemies(4),                // Seed of Corruption
        use(5740).enemies(4).unlessKnown(27243),     // Rain of Fire
        use(48181).keep(),                           // Haunt
        use(30108).keep(),                           // Unstable Affliction
        use(172).keep(),                             // Corruption
        use(980).keep(),                             // Bane of Agony
        use(348).keep().unlessKnown(30108),          // Immolate
        use(1120).below(25),                         // Drain Soul
        use(689).hurt(50),                           // Drain Life
        use(686),                                    // Shadow Bolt
        use(77799),                                  // Fel Flame
    };

    // Balance
    constexpr std::array druidDamage
    {
        use(48505).onSelf().strong(),   // Starfall
        use(33831).strong(),            // Force of Nature
        use(770).keepShared().strong(), // Faerie Fire
        use(16914).enemies(4),          // Hurricane
        use(5570).keep(),               // Insect Swarm
        use(8921).keep(1, 93402),       // Moonfire
        use(78674),                     // Starsurge
        use(2912).proc(48518),          // Starfire
        use(5176),                      // Wrath
    };

    // Feral, as a bear
    constexpr std::array druidTank
    {
        use(5229).onSelf().lowPower(20).healthy(60), // Enrage
        use(77758).enemies(2),                       // Thrash
        use(779).enemies(2),                         // Swipe
        use(33878),                                  // Mangle
        use(99).keepShared(),                        // Demoralizing Roar
        use(80313).keepSelf(80951).strong(),         // Pulverize
        use(33745).keep(3),                          // Lacerate
        use(77758),                                  // Thrash
        use(16857),                                  // Faerie Fire (Feral)
        use(6807).power(50),                         // Maul
        use(6807).unlessKnown(33745),                // Maul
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
        Routine{ DEATHKNIGHT, CombatRole::Damage, deathKnightDamage },
        Routine{ DEATHKNIGHT, CombatRole::Tank, deathKnightTank },
        Routine{ SHAMAN, CombatRole::Damage, shamanDamage },
        Routine{ SHAMAN, CombatRole::Healer, shamanHealer },
        Routine{ MAGE, CombatRole::Damage, mageDamage },
        Routine{ WARLOCK, CombatRole::Damage, warlockDamage },
        Routine{ DRUID, CombatRole::Damage, druidDamage },
        Routine{ DRUID, CombatRole::Tank, druidTank },
        Routine{ DRUID, CombatRole::Healer, druidHealer },
    };
}

std::span<Routine const> Bots::getCataRoutines()
{
    return routines;
}
