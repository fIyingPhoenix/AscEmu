/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace Gnomeregan
{
    enum CreatureEntry : uint32_t
    {
        CN_CAVERNDEEP_BURROWER      = 6206,
        CN_CAVERNDEEP_AMBUSHER      = 6207,
        CN_CHOMPER                  = 6215,
        CN_GRUBBIS                  = 7361,
        CN_THERMAPLUGG              = 7800,
        CN_KERNOBEE                 = 7850,
        CN_WALKING_BOMB             = 7915,
        CN_EMI_SHORTFUSE            = 7998
    };

    enum GameObjectEntry : uint32_t
    {
        GO_RED_ROCKET               = 103820,
        GO_THE_FINAL_CHAMBER        = 142207,
        GO_EXPLOSIVE_CHARGE         = 144065,
        GO_CAVE_IN_NORTH            = 146085,
        GO_CAVE_IN_SOUTH            = 146086
    };

    enum SpellEntry : uint32_t
    {
        SPELL_KNOCK_AWAY            = 10101,
        SPELL_KNOCK_AWAY_ALL        = 11130,
        SPELL_WALKING_BOMB_EFFECT   = 11504,
        SPELL_RED_FIREWORK          = 11542,
        SPELL_EXPLOSION_NORTH       = 12158,
        SPELL_EXPLOSION_SOUTH       = 12159
    };

    enum QuestEntry : uint32_t
    {
        QUEST_A_FINE_MESS           = 2904
    };

    enum TextEntry : uint32_t
    {
        SAY_EMI_START               = 799800,
        SAY_EMI_INTRO_1             = 799801,
        SAY_EMI_INTRO_2             = 799802,
        SAY_EMI_INTRO_3             = 799803,
        SAY_EMI_INTRO_4             = 799804,
        SAY_EMI_LOOK_SOUTH          = 799805,
        SAY_EMI_TROGGS_SOUTH        = 799806,
        SAY_EMI_COMBAT_1            = 799807,
        SAY_EMI_SECOND_CHARGE       = 799808,
        SAY_EMI_SOUTH_SET           = 799809,
        SAY_EMI_SOUTH_10_SECONDS    = 799810,
        SAY_EMI_SOUTH_5_SECONDS     = 799811,
        SAY_EMI_SOUTH_FIRE          = 799812,
        SAY_EMI_SOUTH_DONE          = 799813,
        SAY_EMI_LISTEN              = 799814,
        SAY_EMI_HEARD_NORTH         = 799815,
        SAY_EMI_TROGGS_NORTH        = 799816,
        SAY_EMI_NORTH_SET           = 799817,
        SAY_EMI_NORTH_10_SECONDS    = 799818,
        SAY_EMI_NORTH_5_SECONDS     = 799819,
        SAY_EMI_NICE_WORK           = 799820,
        SAY_EMI_NORTH_FIRE          = 799821,
        SAY_EMI_NORTH_DONE          = 799822,
        SAY_EMI_COMBAT_2            = 799823,

        SAY_GRUBBIS_SPAWN           = 736100,

        SAY_THERMAPLUGG_AGGRO       = 780000,
        SAY_THERMAPLUGG_MACHINES    = 780001,
        SAY_THERMAPLUGG_BOMBS       = 780002,
        SAY_THERMAPLUGG_KILL        = 780003
    };
}
