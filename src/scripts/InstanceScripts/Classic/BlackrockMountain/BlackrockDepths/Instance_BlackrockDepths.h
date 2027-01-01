/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace BlackrockDepths
{
    enum CreatureEntry : uint32_t
    {
        // Ring of Law
        CN_GRIMSTONE                = 10096,
        CN_THELDREN                 = 16059,
        // Vault
        CN_WARBRINGER_CONSTRUCT     = 8905,
        CN_WATCHER_DOOMGRIP         = 9476,
        // Tomb of the Seven
        CN_HATEREL                  = 9034,
        CN_ANGERREL                 = 9035,
        CN_VILEREL                  = 9036,
        CN_GLOOMREL                 = 9037,
        CN_SEETHREL                 = 9038,
        CN_DOOMREL                  = 9039,
        CN_DOPEREL                  = 9040,
        // Iron Hall
        CN_IRONHAND_GUARDIAN        = 8982,
        CN_MAGMUS                   = 9938,
        // Grim Guzzler
        CN_PLUGGER_SPAZZRING        = 9499,
        CN_MISTRESS_NAGMARA         = 9500,
        CN_PHALANX                  = 9502,
        CN_PRIVATE_ROCKNOT          = 9503,
        CN_HURLEY_BLACKBREATH       = 9537,
        CN_BLACKBREATH_CRONY        = 9541,
        CN_RIBBLY_SCREWSPIGOT       = 9543,
        CN_GRIM_PATRON              = 9545,
        CN_GUZZLING_PATRON          = 9547,
        CN_HAMMERED_PATRON          = 9554,
        CN_RIBBLYS_CRONY            = 10043,
        CN_ANVILRAGE_OFFICER        = 8895,
        CN_BLAZING_FIREGUARD        = 8911,
        // Jail
        CN_DUGHAL_STORMWING         = 9022,
        CN_MARSHAL_WINDSOR          = 9023,
        CN_OGRABISI                 = 9677,
        CN_SHILL_DINGER             = 9678,
        CN_TOBIAS_SEECHER           = 9679,
        CN_CREST_KILLER             = 9680,
        CN_JAZ                      = 9681,
        CN_REGINALD_WINDSOR         = 9682,
        // Bridge
        CN_ANVILRAGE_GUARDSMAN      = 8891,
        CN_PYROMANCER_LOREGRAIN     = 9024,
        // Bosses
        CN_ANVILRAGE_RESERVIST      = 8901,
        CN_ANVILRAGE_MEDIC          = 8894,
        CN_SHADOWFORGE_SENATOR      = 8904,
        CN_PRINCESS_MOIRA           = 8929,
        CN_EMPEROR_THAURISSAN       = 9019,
        CN_GENERAL_ANGERFORGE       = 9033,
        CN_AMBASSADOR_FLAMELASH     = 9156,
        CN_BURNING_SPIRIT           = 9178,
        CN_HIGH_PRIESTESS           = 10076
    };

    enum GameObjectEntry : uint32_t
    {
        GO_SECRET_SAFE              = 161495,
        GO_ARENA_GATE_BOSS          = 161522,
        GO_ARENA_GATE_ENTRANCE      = 161523,
        GO_ARENA_GATE_EXIT          = 161524,
        GO_ARENA_GATE_MOBS          = 161525,
        GO_SPECTRAL_CHALICE         = 164869,
        GO_THUNDERBREW_KEG          = 164911,
        GO_DARK_IRON_ALE_MUG        = 165738,
        GO_GRIM_GUZZLER_BOAR        = 165739,
        GO_SUPPLY_CRATE             = 166872,
        GO_CHEST_OF_THE_SEVEN       = 169243,
        GO_SUPPLY_ROOM_DOOR         = 170561,
        GO_CELL_DOOR_CREST          = 170567,
        GO_CELL_DOOR_JAZ            = 170568,
        GO_CELL_DOOR_SHILL          = 170569,
        GO_BAR_DOOR                 = 170571,
        GO_GOLEM_DOOR_NORTH         = 170573,
        GO_GOLEM_DOOR_SOUTH         = 170574,
        GO_THRONE_ROOM_DOOR         = 170575,
        GO_TOMB_ENTRANCE            = 170576,
        GO_TOMB_EXIT                = 170577,
        GO_DWARF_RUNE_1             = 170578,   // seven runes, 170578 to 170584
        GO_KEG_SHOTGUN              = 170607,
        GO_KEG_TRAP                 = 171941,
        GO_SECRET_DOOR              = 174553,
        GO_RELIC_COFFER_DOOR_1      = 174554,   // 174554 to 174564 and 174566
        GO_RELIC_COFFER_DOOR_11     = 174564,
        GO_RELIC_COFFER_DOOR_12     = 174566,
        GO_BRAZIER_1                = 174744,
        GO_BRAZIER_2                = 174745,
        GO_ARENA_SPOILS             = 181074
    };

    enum SpellId : uint32_t
    {
        SPELL_ASHCROMBE_TELEPORT_OUT    = 6422,
        SPELL_STONED                    = 10255,
        SPELL_BURNING_SPIRIT            = 13489,
        SPELL_PRINCESS_PORTAL           = 13912,
        SPELL_MIGHTY_BLOW               = 14099,
        SPELL_DRUNKEN_RAGE              = 14872,
        SPELL_SMELT_DARK_IRON           = 14891,
        SPELL_TEACH_SMELT_DARK_IRON     = 14894,
        SPELL_NAGMARA_LOVE_POTION       = 14928,
        SPELL_NAGMARA_ROCKNOT           = 15064,
        SPELL_WINDSORS_FRENZY           = 15167,
        SPELL_FIREBALL_VOLLEY           = 15285,
        SPELL_NAGMARA_VANISH            = 15341,
        SPELL_GOUT_OF_FLAME             = 15529,
        SPELL_STONED_CHANNEL            = 15533,
        SPELL_THUNDERCLAP               = 15588,
        SPELL_ARENA_FLASH_1             = 15737,
        SPELL_ARENA_FLASH_2             = 15739,
        SPELL_ARENA_FLASH_3             = 15740,
        SPELL_ARENA_FLASH_4             = 15741,
        SPELL_ASHCROMBE_TELEPORT_IN     = 15742,
        SPELL_PICK_POCKET               = 921,
        SPELL_SUMMON_THELDREN           = 27517
    };

    enum TextId : uint32_t
    {
        SAY_GUARD_AGGRO             = 889100,
        SAY_PATROL_1                = 889500,
        SAY_PATROL_2                = 889501,
        SAY_EMPEROR_AGGRO           = 901900,   // three lines
        SAY_EMPEROR_SLAY            = 901903,
        SAY_EMPEROR_SENATOR         = 901904,   // four lines
        SAY_DUGHAL_FREE             = 902200,
        SAY_WINDSOR_AGGRO           = 902300,   // three lines
        SAY_WINDSOR_START           = 902303,
        SAY_WINDSOR_CELL_DUGHAL     = 902304,
        SAY_WINDSOR_DUGHAL_FREE     = 902305,
        SAY_WINDSOR_SUPPLY_1        = 902306,
        SAY_WINDSOR_SUPPLY_2        = 902307,
        SAY_WINDSOR_SUPPLY_3        = 902308,
        SAY_WINDSOR_SUPPLY_4        = 902309,
        SAY_WINDSOR_JAZ_1           = 902310,
        SAY_WINDSOR_JAZ_2           = 902311,
        SAY_WINDSOR_SHILL_1         = 902312,
        SAY_WINDSOR_SHILL_2         = 902313,
        SAY_WINDSOR_SHILL_3         = 902314,
        SAY_WINDSOR_CREST_1         = 902315,
        SAY_WINDSOR_CREST_2         = 902316,
        SAY_WINDSOR_TOBIAS_1        = 902317,
        SAY_WINDSOR_TOBIAS_2        = 902318,
        SAY_WINDSOR_EXIT            = 902319,
        SAY_WINDSOR_END             = 902320,
        EMOTE_ANGERFORGE_ALARM      = 903300,
        SAY_DOOMREL_CHALLENGED      = 903900,
        SAY_PLUGGER_BAR             = 949900,   // four lines
        SAY_PLUGGER_WARNING         = 949904,   // three lines
        SAY_PLUGGER_ANGRY           = 949907,   // two lines
        SAY_PLUGGER_ROBBED          = 949909,
        SAY_NAGMARA_1               = 950000,
        SAY_NAGMARA_2               = 950001,
        EMOTE_NAGMARA_KISS          = 950002,
        SAY_PHALANX_AGGRO           = 950200,
        SAY_ROCKNOT_GOT_ALE         = 950300,
        SAY_ROCKNOT_MORE_ALE        = 950301,
        SAY_ROCKNOT_KEG_1           = 950302,
        SAY_ROCKNOT_KEG_2           = 950303,
        SAY_ROCKNOT_KEG_3           = 950304,
        SAY_ROCKNOT_LEAVES          = 950305,
        EMOTE_ROCKNOT_KISS          = 950306,
        SAY_HURLEY_KEGS             = 953700,
        SAY_HURLEY_AGGRO            = 953701,
        SAY_PATRON_ANGRY            = 954500,   // three lines
        SAY_OGRABISI_CELL           = 967700,
        SAY_SHILL_CELL              = 967800,
        SAY_TOBIAS_FREE_1           = 967900,
        SAY_TOBIAS_FREE_2           = 967901,
        SAY_CREST_CELL              = 968000,
        SAY_MAGMUS_INTRO            = 993800,
        SAY_GRIMSTONE_SENTENCE      = 1009600,
        SAY_GRIMSTONE_WATCH         = 1009601,
        SAY_GRIMSTONE_UNLEASH       = 1009602,
        SAY_GRIMSTONE_THOUGHT_DONE  = 1009603,
        SAY_GRIMSTONE_PUNISHMENT    = 1009604,
        SAY_GRIMSTONE_RIDDANCE      = 1009605
    };

    enum GossipTextId : uint32_t
    {
        GOSSIP_GLOOMREL             = 2598,
        GOSSIP_DOOMREL              = 2601,
        GOSSIP_GLOOMREL_PRICE       = 2604,
        GOSSIP_GLOOMREL_PAID        = 2605,
        GOSSIP_NAGMARA              = 2727,
        GOSSIP_NAGMARA_POTION       = 2729,
        GOSSIP_DUGHAL               = 2846,
        GOSSIP_TOBIAS               = 2847
    };

    enum QuestId : uint32_t
    {
        QUEST_ROYAL_RESCUE_HORDE    = 4003,
        QUEST_THE_SPECTRAL_CHALICE  = 4083,
        QUEST_THE_LOVE_POTION       = 4201,
        QUEST_ROCKNOTS_ALE          = 4295,
        QUEST_JAIL_BREAK            = 4322,
        QUEST_FATE_OF_THE_KINGDOM   = 4362,
        QUEST_THE_CHALLENGE         = 9015
    };

    enum AreaTriggerId : uint32_t
    {
        AT_RING_OF_LAW              = 1526,
        AT_SHADOWFORGE_BRIDGE       = 1786
    };

    enum FactionId : uint32_t
    {
        FACTION_NEUTRAL             = 15,
        FACTION_DARK_IRON           = 54,
        FACTION_PHALANX_BAR_FIGHT   = 122,
        FACTION_WINDSOR             = 250,
        FACTION_MOIRA_FREED         = 734,
        FACTION_TOMB_DWARF          = 754
    };

    enum PathId : uint32_t
    {
        PATH_WINDSOR                = 902300,
        PATH_ROCKNOT_KEGS           = 950300,
        PATH_ROCKNOT_LOVERS         = 950301,
        PATH_HURLEY                 = 953700
    };
}
