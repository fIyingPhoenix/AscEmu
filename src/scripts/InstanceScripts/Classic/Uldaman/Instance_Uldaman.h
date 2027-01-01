/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace Uldaman
{
    enum CreatureEntry : uint32_t
    {
        CN_ARCHAEDAS                = 2748,
        CN_STONE_KEEPER             = 4857,
        CN_EARTHEN_GUARDIAN         = 7076,
        CN_EARTHEN_HALLSHAPER       = 7077,
        CN_EARTHEN_CUSTODIAN        = 7309,
        CN_VAULT_WARDER             = 10120
    };

    enum GameObjectEntry : uint32_t
    {
        GO_TEMPLE_DOOR_UPPER        = 124367,
        GO_ANCIENT_VAULT            = 124369,
        GO_TEMPLE_DOOR_LOWER        = 141869
    };

    enum SpellEntry : uint32_t
    {
        SPELL_GROUND_TREMOR         = 6524,
        SPELL_AWAKEN_GUARDIANS      = 10252,
        SPELL_STONED                = 10255,
        SPELL_AWAKEN_DWARF          = 10259,
        SPELL_ALTAR_OF_ARCHAEDAS    = 10340,
        SPELL_ARCHAEDAS_AWAKENS     = 10347,
        SPELL_ALTAR_OF_THE_KEEPERS  = 11568,
        SPELL_FREEZE_ANIM           = 16245
    };

    enum TextEntry : uint32_t
    {
        SAY_ARCHAEDAS_AGGRO         = 274800,
        SAY_ARCHAEDAS_GUARDIANS     = 274801,
        SAY_ARCHAEDAS_WARDERS       = 274802,
        SAY_ARCHAEDAS_KILL          = 274803,
        EMOTE_ARCHAEDAS_BREAKS_FREE = 274804
    };
}
