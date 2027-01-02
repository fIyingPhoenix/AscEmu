/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotRoutine.hpp"

#include "Objects/Units/Creatures/Summons/SummonDefines.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Spell/Definitions/PowerType.hpp"

#include <array>

// The routines of 7.3.5, see BotRoutine.hpp.

using namespace Bots;

namespace
{
    // Arms
    constexpr std::array warriorDamage
    {
        use(34428).hurt(85),             // Victory Rush
        use(227847).onSelf().enemies(3), // Bladestorm
        use(845).enemies(2),             // Cleave
        use(167105),                     // Colossus Smash
        use(163201).below(20),           // Execute
        use(12294),                      // Mortal Strike
        use(772).keep().above(20),       // Rend
        use(7384),                       // Overpower
        use(1680).enemies(2),            // Whirlwind
        use(1464).power(30),             // Slam
    };

    // Protection
    constexpr std::array warriorTank
    {
        use(34428).hurt(85),                     // Victory Rush
        use(2565).onSelf().hurt(90),             // Shield Block
        use(190456).onSelf().hurt(75).power(40), // Ignore Pain
        use(6343).enemies(2),                    // Thunder Clap
        use(23922),                              // Shield Slam
        use(6572),                               // Revenge
        use(6343),                               // Thunder Clap
        use(20243),                              // Devastate
    };

    // Retribution
    constexpr std::array paladinDamage
    {
        use(53385).enemies(3).resource(POWER_TYPE_HOLY_POWER, 3), // Divine Storm
        use(20271),                                               // Judgment
        use(85256).resource(POWER_TYPE_HOLY_POWER, 3),            // Templar's Verdict
        use(205273),                                              // Wake of Ashes
        use(184575),                                              // Blade of Justice
        use(217020),                                              // Zeal
        use(35395).unlessKnown(217020),                           // Crusader Strike
        use(205228).enemies(2),                                   // Consecration
    };

    // Protection
    constexpr std::array paladinTank
    {
        use(26573),                     // Consecration
        use(31935),                     // Avenger's Shield
        use(53600).gains(132403),       // Shield of the Righteous
        use(20271),                     // Judgment
        use(204019),                    // Blessed Hammer
        use(53595).unlessKnown(204019), // Hammer of the Righteous
    };

    // Holy
    constexpr std::array paladinHealer
    {
        use(20271), // Judgment
        use(35395), // Crusader Strike
        use(26573), // Consecration
    };

    // Marksmanship
    constexpr std::array hunterDamage
    {
        use(193526).onSelf().strong(), // Trueshot
        use(204147),                   // Windburst
        use(131894).strong(),          // A Murder of Crows
        use(2643).enemies(3),          // Multi-Shot
        use(185901),                   // Marked Shot
        use(19434).power(50),          // Aimed Shot
        use(185358),                   // Arcane Shot
    };

    // Outlaw
    constexpr std::array rogueDamage
    {
        use(13877).onSelf().enemies(2),            // Blade Flurry
        use(13750).onSelf().strong().lowPower(40), // Adrenaline Rush
        use(51690).strong().lowPower(50),          // Killing Spree
        use(2098).combo(5),                        // Run Through
        use(2098).combo(2).below(20),              // Run Through
        use(196937).keep(),                        // Ghostly Strike
        use(185763).proc(195627),                  // Pistol Shot
        use(193315),                               // Saber Slash
        use(196819).combo(5).unlessKnown(2098),    // Eviscerate
        use(1752).unlessKnown(193315),             // Sinister Strike
    };

    // Shadow
    constexpr std::array priestDamage
    {
        use(34433).strong(),         // Shadowfiend
        use(228260),                 // Void Eruption
        use(234702).enemies(4),      // Mind Sear
        use(589).keep(),             // Shadow Word: Pain
        use(34914).keep(),           // Vampiric Touch
        use(8092),                   // Mind Blast
        use(32379).below(20),        // Shadow Word: Death
        use(15407),                  // Mind Flay
        use(585).unlessKnown(15407), // Smite
    };

    // Holy
    constexpr std::array priestHealer
    {
        use(88625),        // Holy Word: Chastise
        use(14914).keep(), // Holy Fire
        use(585),          // Smite
    };

    // Frost
    constexpr std::array deathKnightDamage
    {
        use(51271).onSelf().strong(),    // Pillar of Frost
        use(196770).onSelf().enemies(2), // Remorseless Winter
        use(49184).keep(1, 55095),       // Howling Blast
        use(49184).proc(59052),          // Howling Blast
        use(49020).proc(51124),          // Obliterate
        use(49143).power(80),            // Frost Strike
        use(49020),                      // Obliterate
        use(49143),                      // Frost Strike
    };

    // Blood
    constexpr std::array deathKnightTank
    {
        use(195182).gains(195181), // Marrowrend
        use(50842).keep(1, 55078), // Blood Boil
        use(43265).enemies(2),     // Death and Decay
        use(49998).hurt(80),       // Death Strike
        use(49998).power(75),      // Death Strike
        use(50842),                // Blood Boil
        use(206930),               // Heart Strike
        use(195292),               // Death's Caress
    };

    // Elemental
    constexpr std::array shamanDamage
    {
        use(61882).enemies(3),  // Earthquake
        use(188389).keep(),     // Flame Shock
        use(117014),            // Elemental Blast
        use(51505),             // Lava Burst
        use(8042).power(85),    // Earth Shock
        use(188443).enemies(2), // Chain Lightning
        use(188196),            // Lightning Bolt
    };

    // Restoration
    constexpr std::array shamanHealer
    {
        use(188838).keep(), // Flame Shock
        use(51505),         // Lava Burst
        use(403),           // Lightning Bolt
    };

    // Frost
    constexpr std::array mageDamage
    {
        use(214634),             // Ebonbolt
        use(84714).strong(),     // Frozen Orb
        use(190356).enemies(3),  // Blizzard
        use(44614).proc(190446), // Flurry
        use(30455).proc(44544),  // Ice Lance
        use(120).enemies(3),     // Cone of Cold
        use(153595),             // Comet Storm
        use(116),                // Frostbolt
        use(30455),              // Ice Lance
    };

    // Affliction
    constexpr std::array warlockDamage
    {
        use(1454).onSelf().lowPower(25).healthy(60), // Life Tap
        use(6789).hurt(60),                          // Mortal Coil
        use(27243).keep().enemies(4),                // Seed of Corruption
        use(980).keep(),                             // Agony
        use(172).keep(1, 146739),                    // Corruption
        use(30108),                                  // Unstable Affliction
        use(48181),                                  // Haunt
        use(198590),                                 // Drain Soul
        use(232670).unlessKnown(198590),             // Shadow Bolt
        use(234153),                                 // Drain Life
    };

    // Balance
    constexpr std::array druidDamage
    {
        use(191034).enemies(3),     // Starfall
        use(8921).keep(1, 164812),  // Moonfire
        use(93402).keep(1, 164815), // Sunfire
        use(78674),                 // Starsurge
        use(202767),                // New Moon
        use(194153).proc(164547),   // Lunar Strike
        use(194153).enemies(3),     // Lunar Strike
        use(190984),                // Solar Wrath
    };

    // Guardian
    constexpr std::array druidTank
    {
        use(192081).onSelf().hurt(85), // Ironfur
        use(33917),                    // Mangle
        use(106832),                   // Thrash
        use(8921).keep(1, 164812),     // Moonfire
        use(213764),                   // Swipe
        use(6807).power(80),           // Maul
    };

    // Restoration
    constexpr std::array druidHealer
    {
        use(8921).keep(1, 164812),  // Moonfire
        use(93402).keep(1, 164815), // Sunfire
        use(5176),                  // Solar Wrath
    };

    // Windwalker
    constexpr std::array monkDamage
    {
        use(115080).strong(),                               // Touch of Death
        use(101546).enemies(3).resource(POWER_TYPE_CHI, 3), // Spinning Crane Kick
        use(113656).resource(POWER_TYPE_CHI, 3),            // Fists of Fury
        use(107428).resource(POWER_TYPE_CHI, 2),            // Rising Sun Kick
        use(115098),                                        // Chi Wave
        use(100784).proc(116768),                           // Blackout Kick
        use(100784).resource(POWER_TYPE_CHI, 3),            // Blackout Kick
        use(100780),                                        // Tiger Palm
    };

    // Havoc
    constexpr std::array demonHunterDamage
    {
        use(198013),              // Eye Beam
        use(201467).strong(),     // Fury of the Illidari
        use(232893).lowPower(60), // Felblade
        use(188499).enemies(3),   // Blade Dance
        use(162794),              // Chaos Strike
        use(162243),              // Demon's Bite
        use(185123),              // Throw Glaive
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
        Routine{ DEMONHUNTER, CombatRole::Damage, demonHunterDamage },
    };
}

std::span<Routine const> Bots::getLegionRoutines()
{
    return routines;
}
