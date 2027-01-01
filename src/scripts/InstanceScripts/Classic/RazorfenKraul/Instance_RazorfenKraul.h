/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace RazorfenKraul
{
    enum CreatureEntry : uint32_t
    {
        CN_WILLIX_THE_IMPORTER      = 4508,
        CN_RAGING_AGAMAR            = 4514,
        CN_DEATHS_HEAD_WARD_KEEPER  = 4625,
        CN_SNUFFLENOSE_GOPHER       = 4781
    };

    enum GameObjectEntry : uint32_t
    {
        GO_BLUELEAF_TUBER           = 20920,
        GO_AGATHELOS_WARD           = 21099
    };

    enum SpellEntry : uint32_t
    {
        SPELL_SNUFFLENOSE_COMMAND   = 8283
    };

    enum QuestEntry : uint32_t
    {
        QUEST_WILLIX_THE_IMPORTER   = 1144
    };

    enum TextEntry : uint32_t
    {
        SAY_WILLIX_START            = 450800,
        SAY_WILLIX_CHARLGA          = 450801,
        SAY_WILLIX_TRENCH           = 450802,
        SAY_WILLIX_CORNER           = 450803,
        SAY_WILLIX_SMELL            = 450804,
        SAY_WILLIX_WAY_OUT          = 450805,
        SAY_WILLIX_ABOVE_TRENCH     = 450806,
        SAY_WILLIX_ALMOST_OUT       = 450807,
        SAY_WILLIX_THANKS           = 450808,
        SAY_WILLIX_COMBAT_FIRST     = 450809,
        SAY_WILLIX_COMBAT_LAST      = 450812
    };
}
