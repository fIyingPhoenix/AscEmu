/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace SunkenTemple
{
    enum CreatureEntry : uint32_t
    {
        CN_SHADE_OF_ERANIKUS        = 5709,
        CN_JAMMALAN                 = 5710,
        CN_OGOM                     = 5711,
        CN_ZOLO                     = 5712,     // the six protectors, 5712 to 5717
        CN_MIJAN                    = 5717,
        CN_HAKKARI_MINION           = 8437,
        CN_BLOODKEEPER              = 8438,
        CN_SHADE_OF_HAKKAR          = 8440,
        CN_AVATAR_OF_HAKKAR         = 8443,
        CN_NIGHTMARE_SUPPRESSOR     = 8497,
        CN_ATALALARION              = 8580,
        CN_MALFURION_STORMRAGE      = 15362
    };

    enum GameObjectEntry : uint32_t
    {
        GO_ETERNAL_FLAME_1          = 148418,
        GO_ETERNAL_FLAME_2          = 148419,
        GO_ETERNAL_FLAME_3          = 148420,
        GO_ETERNAL_FLAME_4          = 148421,
        GO_ATALAI_STATUE_1          = 148830,   // in the order they have to be used, 148830 to 148835
        GO_IDOL_OF_HAKKAR           = 148838,
        GO_ATALAI_LIGHT_SMALL       = 148883,
        GO_ATALAI_LIGHT_BIG         = 148937,
        GO_EVIL_CIRCLE              = 148998,
        GO_JAMMALAN_BARRIER         = 149431,
        GO_HAKKAR_DOOR_1            = 149432,
        GO_HAKKAR_DOOR_2            = 149433
    };

    enum SpellId : uint32_t
    {
        SPELL_AWAKEN_THE_SOULFLAYER = 12346,
        SPELL_STATUE_POISON         = 12354,
        SPELL_HEX_OF_JAMMALAN       = 12479,
        SPELL_HEX_TRANSFORM         = 12480,
        SPELL_HEX_CHARM             = 12483,
        SPELL_SUPPRESSION           = 12623,
        SPELL_SUMMON_HAKKAR         = 12639,
        SPELL_AVATAR_SUMMONED       = 12948,
        SPELL_SPIRIT_SPAWN_IN       = 17321,
        SPELL_STATUE_FIRE           = 18948,
        SPELL_STATUE_ICE            = 18949
    };

    enum TextId : uint32_t
    {
        SAY_JAMMALAN_INTRO          = 571000,
        SAY_SHADE_FLAME_1           = 844000,
        SAY_SHADE_FLAME_2           = 844001,
        SAY_SHADE_FLAME_3           = 844002,
        SAY_SHADE_FLAME_4           = 844003,
        SAY_SHADE_FAILED            = 844004,
        SAY_AVATAR_SPAWN            = 844300,
        SAY_SUPPRESSOR_1            = 849700,   // four lines
        EMOTE_MALFURION             = 1536200,
        SAY_MALFURION_1             = 1536201,
        SAY_MALFURION_2             = 1536202,
        SAY_MALFURION_3             = 1536203,
        SAY_MALFURION_4             = 1536204
    };

    enum QuestId : uint32_t
    {
        QUEST_CHARGE_OF_THE_DRAGONFLIGHTS   = 8555,
        QUEST_ERANIKUS_TYRANT_OF_THE_DREAM  = 8733
    };

    enum AreaTriggerId : uint32_t
    {
        AT_SHADE_OF_ERANIKUS        = 4016
    };
}
