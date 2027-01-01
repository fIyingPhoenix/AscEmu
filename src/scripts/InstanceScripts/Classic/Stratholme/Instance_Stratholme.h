/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>

namespace Stratholme
{
    enum CreatureEntry : uint32_t
    {
        // Undead side
        CN_SKELETAL_GUARDIAN        = 10390,
        CN_SKELETAL_BERSERKER       = 10391,
        CN_BLACK_GUARD_SENTRY       = 10394,
        CN_THUZADIN_ACOLYTE         = 10399,
        CN_ASHARI_CRYSTAL           = 10415,
        CN_BILE_SPEWER              = 10416,
        CN_VENOM_BELCHER            = 10417,
        CN_MAGISTRATE_BARTHILAS     = 10435,
        CN_BARONESS_ANASTARI        = 10436,
        CN_NERUBENKAN               = 10437,
        CN_MALEKI_THE_PALLID        = 10438,
        CN_RAMSTEIN_THE_GORGER      = 10439,
        CN_BARON_RIVENDARE          = 10440,
        CN_AURIUS                   = 10917,
        CN_MINDLESS_UNDEAD          = 11030,
        CN_YSIDA_HARMON             = 16031,
        CN_JARIEN                   = 16101,
        CN_SOTHOS                   = 16102,
        // Scarlet side
        CN_CRIMSON_GUARDSMAN        = 10418,
        CN_CRIMSON_CONJUROR         = 10419,
        CN_CRIMSON_INITIATE         = 10420,
        CN_CRIMSON_SORCERER         = 10422,
        CN_CRIMSON_GALLANT          = 10424,
        CN_CRIMSON_BATTLE_MAGE      = 10425,
        CN_TIMMY_THE_CRUEL          = 10808,
        CN_DATHROHAN                = 10812,
        CN_BALNAZZAR                = 10813,
        CN_CANNON_MASTER_WILLEY     = 10997,
        CN_CRIMSON_MONK             = 11043,
        CN_CRIMSON_RIFLEMAN         = 11054,
        // Streets
        CN_SPECTRAL_CITIZEN         = 10384,
        CN_GHOSTLY_CITIZEN          = 10385,
        CN_PLAGUED_RAT              = 10441,
        CN_PLAGUED_INSECT           = 10461,
        CN_PLAGUED_MAGGOT           = 10536,
        CN_RESTLESS_SOUL            = 11122,
        CN_FREED_SOUL               = 11136,
        CN_UNDEAD_POSTMAN           = 11142
    };

    enum GameObjectEntry : uint32_t
    {
        GO_TRAP_GATE_SCARLET_1      = 175350,
        GO_TRAP_GATE_SCARLET_2      = 175351,
        GO_TRAP_GATE_UNDEAD_1       = 175354,
        GO_TRAP_GATE_UNDEAD_2       = 175355,
        GO_GAUNTLET_GATE            = 175357,
        GO_SLAUGHTER_SIDE_GATE      = 175358,
        GO_SERVICE_ENTRANCE         = 175368,
        GO_ELDERS_SQUARE_GATE_1     = 175372,
        GO_SLAUGHTER_SQUARE_GATE    = 175373,
        GO_GAUNTLET_SQUARE_GATE     = 175374,
        GO_ELDERS_SQUARE_GATE_2     = 175377,
        GO_ZIGGURAT_NERUBENKAN      = 175379,
        GO_ZIGGURAT_ANASTARI        = 175380,
        GO_ZIGGURAT_MALEKI          = 175381,
        GO_SLAUGHTERHOUSE_DOOR      = 175405,
        GO_BARON_DOOR               = 175796,
        GO_POSTBOX_MARKET_ROW       = 176346,
        GO_POSTBOX_CRUSADERS        = 176349,   // the other five, 176349 to 176353
        GO_POSTBOX_FRAS_SIABI       = 176353,
        GO_YSIDAS_CAGE              = 181071
    };

    enum SpellId : uint32_t
    {
        SPELL_SUICIDE               = 7,
        SPELL_SLAP                  = 6754,
        SPELL_INCORPOREAL_DEFENSE   = 16331,
        SPELL_POSSESS               = 17244,
        SPELL_POSSESSED             = 17246,
        SPELL_POSSESS_INVISIBLE     = 17250,
        SPELL_BALNAZZAR_TRANSFORM   = 17288,
        SPELL_EGANS_BLASTER         = 17368,
        SPELL_SOUL_FREED            = 17370,
        SPELL_TRANSFORM_STUN        = 17398,
        SPELL_SUMMON_FREED_SOUL     = 17408,
        SPELL_SUMMON_POSTMASTER     = 24627,
        SPELL_BARON_SOUL_DRAIN      = 27640,
        SPELL_SUMMON_WINNER_BOX     = 27645,
        SPELL_YSIDA_FREED           = 27773,
        SPELL_BARONS_ULTIMATUM      = 27861
    };

    enum TextId : uint32_t
    {
        SAY_CRYSTAL_DESTROYED       = 1039900,  // one line for each ziggurat
        SAY_SCARLET_BARRICADE       = 1041800,
        SAY_SCARLET_STAIRS          = 1041801,
        SAY_SCARLET_ENTRANCE        = 1041802,
        SAY_SCARLET_HALL_OF_LIGHTS  = 1041803,
        SAY_SCARLET_INNER_1         = 1041804,
        SAY_SCARLET_INNER_2         = 1041805,
        SAY_BARTHILAS_WARNS         = 1043500,
        SAY_BARON_ALL_CRYSTALS      = 1044000,
        SAY_BARON_RUN_START         = 1044001,
        SAY_BARON_RUN_10_MINUTES    = 1044002,
        SAY_BARON_RUN_5_MINUTES     = 1044003,
        SAY_BARON_RUN_FAILED        = 1044004,
        SAY_BARON_RAMSTEIN          = 1044005,
        SAY_BARON_GUARDS_DEAD       = 1044006,
        SAY_DATHROHAN_AGGRO         = 1081200,
        SAY_BALNAZZAR_TRANSFORM     = 1081300,
        SAY_BALNAZZAR_DEATH         = 1081301,
        SAY_AURIUS_AGGRO            = 1091700,
        SAY_AURIUS_DEATH            = 1091701,
        SAY_FREED_SOUL              = 1113600,  // four lines
        SAY_YSIDA_FREED             = 1603100,
        SAY_YSIDA_5_MINUTES         = 1603101,
        SAY_YSIDA_FAILED            = 1603102
    };

    enum GossipTextId : uint32_t
    {
        GOSSIP_AURIUS               = 3755,
        GOSSIP_AURIUS_MEDALLION     = 3756,
        GOSSIP_AURIUS_BARON_DEAD    = 3757
    };

    enum QuestId : uint32_t
    {
        QUEST_THE_MEDALLION_OF_FAITH    = 5122,
        QUEST_THE_RESTLESS_SOULS        = 5282,
        QUEST_DEAD_MANS_PLEA            = 8945
    };

    enum FactionId : uint32_t
    {
        FACTION_AURIUS_FIGHT        = 42
    };
}
