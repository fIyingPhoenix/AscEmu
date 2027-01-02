/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotRoutine.hpp"

#include "Objects/Units/Creatures/Summons/SummonDefines.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Spell/Definitions/PowerType.hpp"

#include <array>

// The routines of 5.4.8, see BotRoutine.hpp.

using namespace Bots;

namespace
{
    // Arms
    constexpr std::array warriorDamage
    {
        use(34428).hurt(85),            // Victory Rush
        use(12328).onSelf().enemies(2), // Sweeping Strikes
        use(46924).onSelf().enemies(3), // Bladestorm
        use(86346).keep(),              // Colossus Smash
        use(12294),                     // Mortal Strike
        use(118000).strong(),           // Dragon Roar
        use(107570),                    // Storm Bolt
        use(5308).below(20),            // Execute
        use(6343).enemies(3),           // Thunder Clap
        use(845).enemies(2).power(60),  // Cleave
        use(7384),                      // Overpower
        use(1464).power(40),            // Slam
        use(78).power(75),              // Heroic Strike
    };

    // Protection
    constexpr std::array warriorTank
    {
        use(34428).hurt(85),             // Victory Rush
        use(2565).onSelf().hurt(90),     // Shield Block
        use(46968).enemies(3),           // Shockwave
        use(6343).enemies(2),            // Thunder Clap
        use(23922),                      // Shield Slam
        use(6572),                       // Revenge
        use(6343).keepShared(1, 115798), // Thunder Clap
        use(20243),                      // Devastate
        use(845).enemies(2).power(75),   // Cleave
        use(78).power(75),               // Heroic Strike
    };

    // Retribution
    constexpr std::array paladinDamage
    {
        use(31801).keepSelf(),                                    // Seal of Truth
        use(20154).keepSelf().unlessKnown(31801),                 // Seal of Righteousness
        use(84963).keepSelf().resource(POWER_TYPE_HOLY_POWER, 3), // Inquisition
        use(53385).enemies(3).resource(POWER_TYPE_HOLY_POWER, 3), // Divine Storm
        use(85256).resource(POWER_TYPE_HOLY_POWER, 3),            // Templar's Verdict
        use(24275).below(20),                                     // Hammer of Wrath
        use(53595).enemies(4),                                    // Hammer of the Righteous
        use(879),                                                 // Exorcism
        use(35395),                                               // Crusader Strike
        use(20271),                                               // Judgment
    };

    // Protection
    constexpr std::array paladinTank
    {
        use(20165).keepSelf(),                         // Seal of Insight
        use(20154).keepSelf().unlessKnown(20165),      // Seal of Righteousness
        use(53600).resource(POWER_TYPE_HOLY_POWER, 3), // Shield of the Righteous
        use(53595).enemies(2),                         // Hammer of the Righteous
        use(35395),                                    // Crusader Strike
        use(20271),                                    // Judgment
        use(31935),                                    // Avenger's Shield
        use(24275).below(20),                          // Hammer of Wrath
        use(26573),                                    // Consecration
        use(119072),                                   // Holy Wrath
    };

    // Holy
    constexpr std::array paladinHealer
    {
        use(20165).keepSelf(), // Seal of Insight
        use(20271),            // Judgment
        use(35395),            // Crusader Strike
    };

    // Marksmanship
    constexpr std::array hunterDamage
    {
        use(1130).keepShared().strong(), // Hunter's Mark
        use(3045).onSelf().strong(),     // Rapid Fire
        use(121818).strong(),            // Stampede
        use(53351).below(20),            // Kill Shot
        use(2643).enemies(3),            // Multi-Shot
        use(1978).keep(1, 118253),       // Serpent Sting
        use(53209),                      // Chimera Shot
        use(117050),                     // Glaive Toss
        use(19434).power(60).above(80),  // Aimed Shot
        use(3044).power(60),             // Arcane Shot
        use(56641),                      // Steady Shot
    };

    // Combat
    constexpr std::array rogueDamage
    {
        use(13877).onSelf().enemies(2),               // Blade Flurry
        use(51690).strong().lowPower(50),             // Killing Spree
        use(13750).onSelf().strong().lowPower(40),    // Adrenaline Rush
        use(5171).keepSelf().combo(2).above(35),      // Slice and Dice
        use(121411).combo(5).enemies(5),              // Crimson Tempest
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
        use(34433).strong(),                           // Shadowfiend
        use(48045).enemies(4),                         // Mind Sear
        use(2944).resource(POWER_TYPE_SHADOW_ORBS, 3), // Devouring Plague
        use(8092),                                     // Mind Blast
        use(32379).below(20),                          // Shadow Word: Death
        use(34914).keep(),                             // Vampiric Touch
        use(589).keep(),                               // Shadow Word: Pain
        use(15407),                                    // Mind Flay
        use(585).unlessKnown(15407),                   // Smite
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
        use(130735).below(35),                        // Soul Reaper
        use(49184).enemies(3),                        // Howling Blast
        use(49020).proc(51124),                       // Obliterate
        use(49184).proc(59052),                       // Howling Blast
        use(49143).power(75),                         // Frost Strike
        use(49020),                                   // Obliterate
        use(49143),                                   // Frost Strike
        use(47541).unlessKnown(49143),                // Death Coil
        use(57330).onSelf(),                          // Horn of Winter
    };

    // Blood
    constexpr std::array deathKnightTank
    {
        use(77575).keep(1, 55095),               // Outbreak
        use(45477).keep(1, 55095),               // Icy Touch
        use(45462).keep(1, 55078),               // Plague Strike
        use(43265).enemies(2),                   // Death and Decay
        use(49998),                              // Death Strike
        use(114866).below(35),                   // Soul Reaper
        use(48721).enemies(2),                   // Blood Boil
        use(56815),                              // Rune Strike
        use(55050),                              // Heart Strike
        use(47541).power(60).unlessKnown(56815), // Death Coil
        use(57330).onSelf(),                     // Horn of Winter
    };

    // Elemental
    constexpr std::array shamanDamage
    {
        use(3599).totem(SUMMON_SLOT_TOTEM_FIRE).strong(), // Searing Totem
        use(61882).enemies(4),                            // Earthquake
        use(8050).keep(),                                 // Flame Shock
        use(51505),                                       // Lava Burst
        use(117014),                                      // Elemental Blast
        use(8042).proc(324, 6),                           // Earth Shock
        use(421).enemies(2),                              // Chain Lightning
        use(51490).lowPower(40),                          // Thunderstorm
        use(73899),                                       // Primal Strike
        use(403),                                         // Lightning Bolt
        use(8042).unlessKnown(51505),                     // Earth Shock
    };

    // Restoration
    constexpr std::array shamanHealer
    {
        use(3599).totem(SUMMON_SLOT_TOTEM_FIRE).strong(), // Searing Totem
        use(8050).keep().strong(),                        // Flame Shock
        use(51505),                                       // Lava Burst
        use(403),                                         // Lightning Bolt
    };

    // Frost
    constexpr std::array mageDamage
    {
        use(84714).strong(),         // Frozen Orb
        use(10).enemies(5),          // Blizzard
        use(120).enemies(3),         // Cone of Cold
        use(1449).enemies(4),        // Arcane Explosion
        use(112948).keep().strong(), // Frost Bomb
        use(114923).keep(),          // Nether Tempest
        use(44457).keep(),           // Living Bomb
        use(44572).proc(44544),      // Deep Freeze
        use(44614).proc(57761),      // Frostfire Bolt
        use(30455).proc(44544),      // Ice Lance
        use(2136).below(10),         // Fire Blast
        use(116),                    // Frostbolt
        use(44614).unlessKnown(116), // Frostfire Bolt
        use(2136),                   // Fire Blast
        use(30455),                  // Ice Lance
    };

    // Affliction
    constexpr std::array warlockDamage
    {
        use(1454).onSelf().lowPower(25).healthy(60), // Life Tap
        use(6789).hurt(60),                          // Mortal Coil
        use(1490).keepShared().strong(),             // Curse of the Elements
        use(27243).keep().enemies(4),                // Seed of Corruption
        use(980).keep(),                             // Agony
        use(172).keep(1, 146739),                    // Corruption
        use(30108).keep(),                           // Unstable Affliction
        use(48181).keep(),                           // Haunt
        use(1120).below(20),                         // Drain Soul
        use(689).hurt(50),                           // Drain Life
        use(103103),                                 // Malefic Grasp
        use(686).unlessKnown(103103),                // Shadow Bolt
        use(77799),                                  // Fel Flame
    };

    // Balance
    constexpr std::array druidDamage
    {
        use(48505).onSelf(),            // Starfall
        use(770).keepShared().strong(), // Faerie Fire
        use(16914).enemies(4),          // Hurricane
        use(8921).keep(),               // Moonfire
        use(93402).keep(),              // Sunfire
        use(78674),                     // Starsurge
        use(2912).proc(48518),          // Starfire
        use(5176),                      // Wrath
    };

    // Guardian
    constexpr std::array druidTank
    {
        use(5229).onSelf().lowPower(30), // Enrage
        use(62606).onSelf().hurt(85),    // Savage Defense
        use(77758).keep(),               // Thrash
        use(779).enemies(3),             // Swipe
        use(33878),                      // Mangle
        use(33745),                      // Lacerate
        use(770),                        // Faerie Fire
        use(77758),                      // Thrash
        use(6807).power(85),             // Maul
    };

    // Restoration
    constexpr std::array druidHealer
    {
        use(8921).keep(), // Moonfire
        use(5176),        // Wrath
    };

    // Windwalker
    constexpr std::array monkDamage
    {
        use(115080).below(10),                                 // Touch of Death
        use(101546).enemies(3),                                // Spinning Crane Kick
        use(100787).gains(125359).resource(POWER_TYPE_CHI, 1), // Tiger Palm
        use(107428).resource(POWER_TYPE_CHI, 2),               // Rising Sun Kick
        use(113656).resource(POWER_TYPE_CHI, 3).lowPower(60),  // Fists of Fury
        use(115098),                                           // Chi Wave
        use(100784).resource(POWER_TYPE_CHI, 2),               // Blackout Kick
        use(115072).onSelf().hurt(80),                         // Expel Harm
        use(100780),                                           // Jab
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
        Routine{ MONK, CombatRole::Damage, monkDamage },
    };
}

std::span<Routine const> Bots::getMopRoutines()
{
    return routines;
}
