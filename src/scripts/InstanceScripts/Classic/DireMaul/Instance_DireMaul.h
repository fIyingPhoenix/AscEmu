/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace DireMaul
{
    enum CreatureEntry : uint32_t
    {
        // East
        CN_ZEVRIM_THORNHOOF         = 11490,
        CN_OLD_IRONBARK             = 11491,
        CN_ALZZIN_THE_WILDSHAPER    = 11492,
        CN_IRONBARK_THE_REDEEMED    = 14241,
        // West
        CN_HIGHBORNE_SUMMONER       = 11466,
        CN_ARCANE_ABERRATION        = 11480,
        CN_MANA_REMNANT             = 11483,
        CN_PRINCE_TORTHELDRIN       = 11486,
        CN_TENDRIS_WARPWOOD         = 11489,
        CN_IMMOLTHAR                = 11496,
        CN_XOROTHIAN_IMP            = 14482,
        CN_DREAD_GUARD              = 14483,
        CN_JEEVEE                   = 14500,
        CN_XOROTHIAN_DREADSTEED     = 14502,
        CN_DREADSTEED_SPIRIT        = 14504,
        // North
        CN_KING_GORDOK              = 11501,
        CN_GUARD_FENGUS             = 14321,
        CN_STOMPER_KREEG            = 14322,
        CN_GUARD_SLIPKIK            = 14323,
        CN_CHORUSH_THE_OBSERVER     = 14324,
        CN_CAPTAIN_KROMCRUSH        = 14325,
        CN_GUARD_MOLDAR             = 14326,
        CN_MIZZLE_THE_CRAFTY        = 14353
    };

    enum GameObjectEntry : uint32_t
    {
        GO_CONSERVATORY_DOOR        = 176907,
        GO_CRUMBLE_WALL             = 177220,
        GO_WARPWOOD_DOOR            = 177221,
        GO_CRYSTAL_GENERATOR_2      = 177257,
        GO_CRYSTAL_GENERATOR_3      = 177258,
        GO_CRYSTAL_GENERATOR_1      = 177259,
        GO_CORRUPTED_VINE           = 179502,
        GO_FORCE_FIELD              = 179503,
        GO_CRYSTAL_GENERATOR_4      = 179504,
        GO_CRYSTAL_GENERATOR_5      = 179505,
        GO_FIXED_TRAP               = 179512,
        GO_WEST_LIBRARY_DOOR        = 179550,
        GO_FELVINE_SHARD            = 179559,
        GO_PRINCES_CHEST_AURA       = 179563,
        GO_GORDOK_TRIBUTE           = 179564,
        GO_RITUAL_CIRCLE            = 179668,
        GO_RITUAL_SYMBOL_1          = 179669,
        GO_RITUAL_SYMBOL_2          = 179670,
        GO_RITUAL_SYMBOL_3          = 179671,
        GO_WHEEL_OF_BLACK_MARCH     = 179672,
        GO_DOOMSDAY_CANDLE          = 179673,
        GO_BELL_OF_DETHMOORA        = 179674,
        GO_DREADSTEED_PORTAL        = 179681
    };

    enum SpellId : uint32_t
    {
        SPELL_ENRAGE                = 8599,
        SPELL_SPIRIT_SPAWN_OUT      = 17680,
        SPELL_GORDOK_OGRE_SUIT      = 22736,
        SPELL_KING_OF_THE_GORDOK    = 22799,
        SPELL_ICE_LOCK              = 22856,
        SPELL_RITUAL_BELL_AURA      = 23117,
        SPELL_BLACK_MARCH_BLESSING  = 23120,
        SPELL_RELEASE_JEEVEE        = 23136,
        SPELL_JEEVEE_SUMMONS_OBJECT = 23140,
        SPELL_SUMMON_DREADSTEED     = 23152,
        SPELL_RITUAL_CANDLE_AURA    = 23226,
        SPELL_DEMON_TELEPORT        = 29216
    };

    enum TextId : uint32_t
    {
        SAY_SUMMONER_DEMON_LOOSE    = 1146600,
        SAY_PRINCE_FREE             = 1148600,
        SAY_IRONBARK_REDEEMED       = 1424100,
        SAY_IRONBARK_AS_YOU_WISH    = 1424101,
        SAY_SLIPKIK_TRAP            = 1432300,
        SAY_CHORUSH_KING_DEAD       = 1432400,
        SAY_KROMCRUSH_LEAVES        = 1432500,
        SAY_MIZZLE_KING_DEAD        = 1435300,
        SAY_MIZZLE_NEW_KING         = 1435301,
        SAY_JEEVEE_FREE             = 1450000,
        SAY_JEEVEE_BELL             = 1450001,
        SAY_JEEVEE_WHEEL            = 1450002,
        SAY_JEEVEE_CANDLE           = 1450003,
        SAY_JEEVEE_LEAVES           = 1450004
    };

    enum GossipTextId : uint32_t
    {
        GOSSIP_IRONBARK             = 6695,
        GOSSIP_MIZZLE_NEW_KING      = 6876,
        GOSSIP_MIZZLE_IS_KING       = 6882,
        GOSSIP_MIZZLE_TRIBUTE       = 6895,
        GOSSIP_KROMCRUSH_OGRE       = 6913,
        GOSSIP_KROMCRUSH_KING       = 6914,
        GOSSIP_KROMCRUSH_PRISONERS  = 6915,
        GOSSIP_MIZZLE_HENCHMEN      = 6916,
        GOSSIP_MIZZLE_SHOWN         = 6918,
        GOSSIP_KROMCRUSH_TASK       = 6920,
        GOSSIP_KROMCRUSH_WORTHY     = 6922
    };

    enum QuestId : uint32_t
    {
        QUEST_A_BROKEN_TRAP         = 1193
    };

    enum FactionId : uint32_t
    {
        FACTION_MONSTER             = 14,
        FACTION_FRIENDLY            = 35,
        FACTION_OGRE                = 45
    };

    enum PathId : uint32_t
    {
        PATH_IRONBARK               = 1424100,
        PATH_KROMCRUSH              = 1432500,
        PATH_MIZZLE                 = 1435300,
        PATH_JEEVEE                 = 1450000
    };
}
