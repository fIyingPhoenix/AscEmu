/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotRoutine.hpp"

#include "Objects/Units/Creatures/Summons/SummonDefines.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Spell/Definitions/PowerType.hpp"

#include <array>

// The routines of 3.3.5a, see BotRoutine.hpp.

using namespace Bots;

namespace
{
    // Arms, in battle stance
    constexpr std::array warriorDamage
    {
        use(2687).onSelf().lowPower(30).healthy(60), // Bloodrage
        use(34428),                                  // Victory Rush
        use(12328).onSelf().enemies(2),              // Sweeping Strikes
        use(46924).onSelf().enemies(3),              // Bladestorm
        use(772).keep().above(25),                   // Rend
        use(7384),                                   // Overpower
        use(5308).below(20),                         // Execute
        use(5308).proc(52437),                       // Execute
        use(12294),                                  // Mortal Strike
        use(6343).keepShared().enemies(3),           // Thunder Clap
        use(845).enemies(2).power(50),               // Cleave
        use(1464).power(30),                         // Slam
        use(78).power(60),                           // Heroic Strike
    };

    // Protection
    constexpr std::array warriorTank
    {
        use(2687).onSelf().lowPower(30).healthy(60), // Bloodrage
        use(2565).onSelf().hurt(85),                 // Shield Block
        use(46968).enemies(2),                       // Shockwave
        use(6343).enemies(2),                        // Thunder Clap
        use(23922),                                  // Shield Slam
        use(6572),                                   // Revenge
        use(6343).keepShared(),                      // Thunder Clap
        use(1160).keepShared(),                      // Demoralizing Shout
        use(12809),                                  // Concussion Blow
        use(20243),                                  // Devastate
        use(7386).keepShared(5),                     // Sunder Armor
        use(845).enemies(2).power(50),               // Cleave
        use(78).power(55),                           // Heroic Strike
    };

    // Retribution
    constexpr std::array paladinDamage
    {
        use(31801).keepSelf(),                    // Seal of Vengeance
        use(53736).keepSelf(),                    // Seal of Corruption
        use(21084).keepSelf().unlessKnown(20375), // Seal of Righteousness
        use(20375).keepSelf(),                    // Seal of Command
        use(24275).below(20),                     // Hammer of Wrath
        use(53408),                               // Judgement of Wisdom
        use(20271),                               // Judgement of Light
        use(35395),                               // Crusader Strike
        use(53385),                               // Divine Storm
        use(879).proc(59578),                     // Exorcism
        use(26573).power(40),                     // Consecration
        use(879).unlessKnown(53385),              // Exorcism
    };

    // Protection
    constexpr std::array paladinTank
    {
        use(20925).keepSelf(), // Holy Shield
        use(31801).keepSelf(), // Seal of Vengeance
        use(53736).keepSelf(), // Seal of Corruption
        use(21084).keepSelf(), // Seal of Righteousness
        use(31935),            // Avenger's Shield
        use(53595),            // Hammer of the Righteous
        use(53600),            // Shield of Righteousness
        use(26573),            // Consecration
        use(53408),            // Judgement of Wisdom
        use(20271),            // Judgement of Light
    };

    // Holy
    constexpr std::array paladinHealer
    {
        use(20166).keepSelf(),                    // Seal of Wisdom
        use(21084).keepSelf().unlessKnown(20166), // Seal of Righteousness
        use(53408),                               // Judgement of Wisdom
        use(20271),                               // Judgement of Light
    };

    // Marksmanship
    constexpr std::array hunterDamage
    {
        use(1130).keepShared().strong(), // Hunter's Mark
        use(3045).onSelf().strong(),     // Rapid Fire
        use(53351).below(20),            // Kill Shot
        use(1510).enemies(4),            // Volley
        use(1978).keep(),                // Serpent Sting
        use(53209),                      // Chimera Shot
        use(19434),                      // Aimed Shot
        use(2643).unlessKnown(19434),    // Multi-Shot
        use(3044).power(30),             // Arcane Shot
        use(56641),                      // Steady Shot
        use(1495),                       // Mongoose Bite
        use(2973),                       // Raptor Strike
    };

    // Combat
    constexpr std::array rogueDamage
    {
        use(13877).onSelf().enemies(2),               // Blade Flurry
        use(51690).strong().lowPower(50),             // Killing Spree
        use(13750).onSelf().strong().lowPower(40),    // Adrenaline Rush
        use(5171).keepSelf().combo(2).above(35),      // Slice and Dice
        use(51723).enemies(4),                        // Fan of Knives
        use(1943).keep().combo(5).strong().above(40), // Rupture
        use(2098).combo(5),                           // Eviscerate
        use(2098).combo(2).below(25),                 // Eviscerate
        use(14251),                                   // Riposte
        use(1752),                                    // Sinister Strike
    };

    // Shadow
    constexpr std::array priestDamage
    {
        use(34433).strong().lowPower(60),     // Shadowfiend
        use(48045).enemies(4),                // Mind Sear
        use(34914).keep(),                    // Vampiric Touch
        use(2944).keep(),                     // Devouring Plague
        use(589).keep(),                      // Shadow Word: Pain
        use(8092),                            // Mind Blast
        use(32379).below(20).healthy(50),     // Shadow Word: Death
        use(15407),                           // Mind Flay
        use(14914).keep().unlessKnown(15473), // Holy Fire
        use(585).unlessKnown(15407),          // Smite
    };

    // Holy
    constexpr std::array priestHealer
    {
        use(34433).strong().lowPower(60), // Shadowfiend
        use(589).keep().strong(),         // Shadow Word: Pain
        use(14914).keep(),                // Holy Fire
        use(585),                         // Smite
    };

    // Frost, two-handed
    constexpr std::array deathKnightDamage
    {
        use(51271).onSelf().strong(),  // Unbreakable Armor
        use(45477).keep(1, 55095),     // Icy Touch
        use(45462).keep(1, 55078),     // Plague Strike
        use(49184).enemies(2),         // Howling Blast
        use(49184).proc(59052),        // Howling Blast
        use(49020),                    // Obliterate
        use(49143).power(40),          // Frost Strike
        use(47541).unlessKnown(49143), // Death Coil
        use(45902),                    // Blood Strike
    };

    // Blood
    constexpr std::array deathKnightTank
    {
        use(45477).keep(1, 55095),     // Icy Touch
        use(45462).keep(1, 55078),     // Plague Strike
        use(43265).enemies(2),         // Death and Decay
        use(48721).enemies(3),         // Blood Boil
        use(49998),                    // Death Strike
        use(56815),                    // Rune Strike
        use(55050),                    // Heart Strike
        use(45902).unlessKnown(55050), // Blood Strike
        use(47541).power(60),          // Death Coil
    };

    // Elemental
    constexpr std::array shamanDamage
    {
        use(30706).totem(SUMMON_SLOT_TOTEM_FIRE).strong(),                   // Totem of Wrath
        use(3599).totem(SUMMON_SLOT_TOTEM_FIRE).strong().unlessKnown(30706), // Searing Totem
        use(51490).lowPower(50),                                             // Thunderstorm
        use(8050).keep(),                                                    // Flame Shock
        use(51505),                                                          // Lava Burst
        use(17364),                                                          // Stormstrike
        use(421),                                                            // Chain Lightning
        use(403),                                                            // Lightning Bolt
        use(8042),                                                           // Earth Shock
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
        use(31687).onSelf().strong(), // Summon Water Elemental
        use(10).enemies(4),           // Blizzard
        use(120).enemies(3),          // Cone of Cold
        use(1449).enemies(3),         // Arcane Explosion
        use(44572).proc(44544),       // Deep Freeze
        use(44614).proc(57761),       // Frostfire Bolt
        use(30455).proc(44544),       // Ice Lance
        use(2136).below(10),          // Fire Blast
        use(116),                     // Frostbolt
        use(133).unlessKnown(116),    // Fireball
        use(2136),                    // Fire Blast
        use(30455),                   // Ice Lance
    };

    // Affliction
    constexpr std::array warlockDamage
    {
        use(1454).onSelf().lowPower(25).healthy(60), // Life Tap
        use(6789).hurt(40),                          // Death Coil
        use(27243).keep().enemies(4),                // Seed of Corruption
        use(5740).enemies(4).unlessKnown(27243),     // Rain of Fire
        use(48181).keep(),                           // Haunt
        use(30108).keep(),                           // Unstable Affliction
        use(172).keep(),                             // Corruption
        use(980).keep(),                             // Curse of Agony
        use(348).keep().unlessKnown(30108),          // Immolate
        use(1120).below(25),                         // Drain Soul
        use(689).hurt(50),                           // Drain Life
        use(686),                                    // Shadow Bolt
    };

    // Balance
    constexpr std::array druidDamage
    {
        use(48505).onSelf().strong(),   // Starfall
        use(33831).strong(),            // Force of Nature
        use(770).keepShared().strong(), // Faerie Fire
        use(16914).enemies(4),          // Hurricane
        use(8921).keep(),               // Moonfire
        use(5570).keep(),               // Insect Swarm
        use(2912).proc(48518),          // Starfire
        use(5176),                      // Wrath
    };

    // Feral Combat, as a bear
    constexpr std::array druidTank
    {
        use(5229).onSelf().lowPower(20).healthy(60), // Enrage
        use(33878),                                  // Mangle (Bear)
        use(16857),                                  // Faerie Fire (Feral)
        use(99).keepShared(),                        // Demoralizing Roar
        use(779).enemies(2),                         // Swipe
        use(33745).keep(5),                          // Lacerate
        use(779).power(50),                          // Swipe
        use(6807).power(40),                         // Maul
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

std::span<Routine const> Bots::getWotlkRoutines()
{
    return routines;
}
