/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace RazorfenDowns
{
    enum CreatureEntry : uint32_t
    {
        CN_TOMB_FIEND               = 7349,
        CN_TOMB_REAVER              = 7351,
        CN_TUTENKASH                = 7355,
        CN_BELNISTRASZ              = 8516,
        CN_IDOL_ROOM_SPAWNER        = 8611
    };

    enum GameObjectEntry : uint32_t
    {
        GO_GONG                     = 148917,
        GO_IDOL_OVEN_FIRE           = 151951,
        GO_IDOL_CUP_FIRE            = 151952,
        GO_IDOL_MOUTH_FIRE          = 151973,
        GO_BELNISTRASZ_BRAZIER      = 152097
    };

    enum SpellEntry : uint32_t
    {
        SPELL_FIREBALL              = 9053,
        SPELL_FROST_NOVA            = 11831,
        SPELL_IDOL_ROOM_WAVE        = 12694,
        SPELL_IDOL_SHUTDOWN         = 12774,
        SPELL_IDOL_ROOM_SHAKE       = 12816,
        SPELL_IDOL_ROOM_PLAGUEMAW   = 12949
    };

    enum QuestEntry : uint32_t
    {
        QUEST_EXTINGUISHING_THE_IDOL = 3525
    };

    enum TextEntry : uint32_t
    {
        SAY_BELNISTRASZ_START       = 851600,
        SAY_BELNISTRASZ_RITUAL      = 851601,
        SAY_BELNISTRASZ_3_MINUTES   = 851602,
        SAY_BELNISTRASZ_2_MINUTES   = 851603,
        SAY_BELNISTRASZ_1_MINUTE    = 851604,
        SAY_BELNISTRASZ_DONE        = 851605,
        SAY_BELNISTRASZ_COMBAT_FIRST = 851606,
        SAY_BELNISTRASZ_COMBAT_LAST = 851609
    };
}
