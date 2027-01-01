/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace Maraudon
{
    enum CreatureEntry : uint32_t
    {
        CN_NOXXION                  = 13282,
        CN_SPEWED_LARVA             = 13533
    };

    enum GameObjectEntry : uint32_t
    {
        GO_LARVA_SPEWER             = 178559,
        GO_CORRUPTION_SPEWER        = 178570
    };

    enum SpellId : uint32_t
    {
        SPELL_SUMMON_SPAWNS         = 21707,
        SPELL_DISSOLVED             = 21708,
        SPELL_UPPERCUT              = 22916
    };
}
