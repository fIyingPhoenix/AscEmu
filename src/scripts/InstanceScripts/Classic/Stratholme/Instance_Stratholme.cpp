/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "DungeonEventScript.h"
#include "Instance_Stratholme.h"

#include "Management/Gossip/GossipMenu.hpp"
#include "Management/Gossip/GossipScript.hpp"
#include "Management/QuestMgr.h"
#include "Management/QuestProperties.hpp"
#include "Movement/MovementManager.h"
#include "Objects/Units/Creatures/Pet.h"
#include "Server/Script/CreatureAIScript.hpp"
#include "Server/Script/ScriptMgr.hpp"

#include <algorithm>
#include <array>
#include <set>
#include <sstream>
#include <vector>

using namespace Stratholme;

namespace
{
    constexpr uint32_t Minute = 60000;

    const LocationVector BarthilasFleePoint = { 3725.577f, -3599.484f, 142.367f };
    const LocationVector BarthilasSquarePosition = { 4068.284f, -3535.678f, 122.771f, 2.50f };

    // Slaughterhouse and the square in front of it
    const LocationVector SquareCenter = { 4033.044f, -3431.031f, 119.055f };
    const LocationVector RamsteinPosition = { 4032.643f, -3378.546f, 119.752f, 4.74f };
    const LocationVector UndeadPosition = { 3969.357f, -3391.871f, 119.116f, 5.91f };
    const LocationVector YsidaCagePosition = { 4044.78f, -3333.68f, 115.53f, 4.15f };
    const LocationVector YsidaFreePosition = { 4041.9f, -3337.6f, 115.06f, 3.82f };
    constexpr float SquareRange = 120.0f;
    constexpr uint32_t UndeadCount = 30;
    constexpr uint32_t BlackGuardCount = 5;

    struct Ziggurat
    {
        uint32_t bossEntry;
        uint32_t doorEntry;
    };

    constexpr std::array<Ziggurat, 3> Ziggurats =
    {{
        { CN_BARONESS_ANASTARI, GO_ZIGGURAT_ANASTARI },
        { CN_NERUBENKAN, GO_ZIGGURAT_NERUBENKAN },
        { CN_MALEKI_THE_PALLID, GO_ZIGGURAT_MALEKI }
    }};
    constexpr uint32_t AllCrystalsGone = 0x7;
    constexpr float AcolyteRange = 35.0f;
    constexpr float CrystalRange = 50.0f;

    // The places the crusade defends, one after the other
    enum DefensePoint : uint8_t
    {
        LastBarricade,
        BastionStairs,
        Courtyard,              // Timmy comes when it is lost
        BastionEntrance,
        HallOfLights,
        InnerBastion1,
        InnerBastion2,
        FirstBarricades,
        DefensePointCount
    };

    struct DefensePlace
    {
        LocationVector position;
        float range;
    };

    const std::array<DefensePlace, DefensePointCount> DefensePlaces =
    {{
        { { 3662.84f, -3175.15f, 126.559f }, 8.0f },
        { { 3661.57f, -3157.80f, 128.945f }, 8.0f },
        { { 3668.60f, -3183.31f, 126.215f }, 40.0f },
        { { 3646.49f, -3072.84f, 134.207f }, 8.0f },
        { { 3599.28f, -3107.91f, 134.204f }, 8.0f },
        { { 3485.98f, -3087.02f, 135.080f }, 8.0f },
        { { 3436.74f, -3090.19f, 135.085f }, 8.0f },
        { { 3661.89f, -3192.89f, 126.691f }, 8.0f }
    }};

    constexpr std::array<uint32_t, 5> Defenders = { CN_CRIMSON_INITIATE, CN_CRIMSON_GALLANT, CN_CRIMSON_GUARDSMAN, CN_CRIMSON_CONJUROR, CN_CRIMSON_BATTLE_MAGE };

    const std::array<LocationVector, 3> LastBarricadePosts = {{ { 3658.43f, -3178.07f, 126.696f }, { 3665.62f, -3173.88f, 126.551f }, { 3662.84f, -3175.15f, 126.559f } }};
    const std::array<LocationVector, 3> StairsPosts = {{ { 3656.91f, -3161.94f, 128.359f }, { 3664.29f, -3157.06f, 128.357f }, { 3661.57f, -3157.80f, 128.945f } }};

    const LocationVector TimmyPosition = { 3614.702f, -3187.642f, 131.406f, 4.024f };

    struct Reinforcement
    {
        LocationVector from;
        LocationVector to;
    };

    const Reinforcement ScourgeEntrance = { { 3647.36f, -3139.70f, 134.78f, 2.1962f }, { 3642.50f, -3106.24f, 134.18f } };
    const Reinforcement ScourgeInnerBastion = { { 3547.85f, -3076.46f, 135.00f, 2.2269f }, { 3512.21f, -3066.85f, 135.00f } };
    const Reinforcement ScourgeThrone = { { 3492.44f, -3077.72f, 135.00f, 2.1680f }, { 3443.18f, -3083.90f, 135.01f } };
    const LocationVector ScarletHallPosition = { 3598.213f, -3094.812f, 135.657f, 5.3425f };
    const std::array<LocationVector, 2> ScarletHallPosts = {{ { 3602.198f, -3096.243f, 134.120f }, { 3598.152f, -3098.927f, 134.120f } }};
    const LocationVector ScarletInnerPosition = { 3432.967f, -3069.643f, 136.529f, 5.3425f };
    const std::array<LocationVector, 2> ScarletInnerPosts = {{ { 3441.795f, -3077.431f, 135.000f }, { 3437.445f, -3080.316f, 135.000f } }};

    // The two gates that fall behind a group
    struct GateTrap
    {
        LocationVector position;
        uint32_t firstGate;
        uint32_t secondGate;
    };

    const std::array<GateTrap, 2> GateTraps =
    {{
        { { 3612.29f, -3335.39f, 124.077f }, GO_TRAP_GATE_SCARLET_1, GO_TRAP_GATE_SCARLET_2 },
        { { 3919.88f, -3547.34f, 134.269f }, GO_TRAP_GATE_UNDEAD_1, GO_TRAP_GATE_UNDEAD_2 }
    }};
    constexpr float GateTrapRange = 5.5f;
    constexpr uint32_t VerminCount = 30;
    constexpr std::array<uint32_t, 3> Vermin = { CN_PLAGUED_RAT, CN_PLAGUED_MAGGOT, CN_PLAGUED_INSECT };

    bool isWithin2d(LocationVector const& first, LocationVector const& second, float range)
    {
        const float x = first.x - second.x;
        const float y = first.y - second.y;
        return x * x + y * y <= range * range;
    }
}

class StratholmeInstanceScript : public DungeonEventScript
{
public:
    explicit StratholmeInstanceScript(WorldMap* pMapMgr) : DungeonEventScript(pMapMgr)
    {
        openElderSquare();
        for (GateTrap const& trap : GateTraps)
        {
            openDoor(trap.firstGate);
            openDoor(trap.secondGate);
        }

        m_gateCheckTimer.start(1000);
    }

    static InstanceScript* Create(WorldMap* pMapMgr) { return new StratholmeInstanceScript(pMapMgr); }

    //////////////////////////////////////////////////////////////////////////////////////////
    // hooks

    void OnCreaturePushToWorld(Creature* creature) override
    {
        switch (creature->getEntry())
        {
            case CN_MAGISTRATE_BARTHILAS:
                if (m_hasBarthilasFled && !creature->isSummon() && !isWithin2d(creature->GetPosition(), BarthilasSquarePosition, 50.0f))
                    m_moveBarthilasTimer.start(500);
                break;
            case CN_DATHROHAN:
                if (m_isBalnazzarDead)
                    m_removeDathrohanTimer.start(500);
                break;
            case CN_AURIUS:
                if (!m_isAuriusFighting)
                    creature->setStandState(STANDSTATE_KNEEL);
                break;
            default:
                break;
        }
    }

    void OnGameObjectActivate(GameObject* gameObject, Player* player) override
    {
        const uint32_t entry = gameObject->getEntry();
        if (entry == GO_POSTBOX_MARKET_ROW || (entry >= GO_POSTBOX_CRUSADERS && entry <= GO_POSTBOX_FRAS_SIABI))
            openPostbox(gameObject, player);
        else if (entry == GO_SERVICE_ENTRANCE)
            warnBaron();
        else if (entry == GO_GAUNTLET_GATE)
            startBaronRun();
    }

    void OnCreatureEnterCombat(Creature* creature, Unit* /*target*/) override
    {
        switch (creature->getEntry())
        {
            case CN_MAGISTRATE_BARTHILAS:
                if (!m_hasBarthilasFled)
                {
                    closeDoor(GO_ELDERS_SQUARE_GATE_1);
                    closeDoor(GO_ELDERS_SQUARE_GATE_2);
                }
                break;
            case CN_BILE_SPEWER:
            case CN_VENOM_BELCHER:
                startSlaughter(creature);
                break;
            case CN_RAMSTEIN_THE_GORGER:
            case CN_MINDLESS_UNDEAD:
            case CN_BLACK_GUARD_SENTRY:
                closeDoor(GO_GAUNTLET_SQUARE_GATE);
                break;
            case CN_BARON_RIVENDARE:
                m_isBaronFighting = true;
                closeDoor(GO_BARON_DOOR);
                closeDoor(GO_GAUNTLET_SQUARE_GATE);
                if (m_hasAuriusMedallion)
                    m_auriusTimer.start(5000);
                break;
            default:
                break;
        }
    }

    void OnCreatureLeaveCombat(Creature* creature) override
    {
        switch (creature->getEntry())
        {
            case CN_MAGISTRATE_BARTHILAS:
                openElderSquare();
                break;
            case CN_BILE_SPEWER:
            case CN_VENOM_BELCHER:
                if (m_slaughter == SlaughterState::Abominations && isSquareLost())
                {
                    m_slaughter = SlaughterState::Waiting;
                    m_abominationTimer.stop();
                    openDoor(GO_GAUNTLET_SQUARE_GATE);
                }
                break;
            case CN_RAMSTEIN_THE_GORGER:
            case CN_MINDLESS_UNDEAD:
            case CN_BLACK_GUARD_SENTRY:
                if (isSquareLost())
                    openDoor(GO_GAUNTLET_SQUARE_GATE);
                break;
            case CN_BARON_RIVENDARE:
                m_isBaronFighting = false;
                m_auriusTimer.stop();
                openDoor(GO_BARON_DOOR);
                openDoor(GO_GAUNTLET_SQUARE_GATE);
                break;
            case CN_BALNAZZAR:
                if (findLivingPlayer(creature->GetPosition(), 60.0f) == nullptr)
                {
                    creature->despawn(500, 0);
                    spawnCreatureAt(CN_DATHROHAN, creature->GetSpawnPosition());
                }
                break;
            default:
                break;
        }
    }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr)
            return;

        switch (victim->getEntry())
        {
            case CN_BARONESS_ANASTARI:
            case CN_NERUBENKAN:
            case CN_MALEKI_THE_PALLID:
                onZigguratBossDied(victim->getEntry());
                break;
            case CN_THUZADIN_ACOLYTE:
                checkAcolytes(victim);
                break;
            case CN_MAGISTRATE_BARTHILAS:
                openElderSquare();
                break;
            case CN_BILE_SPEWER:
            case CN_VENOM_BELCHER:
                onAbominationDied(victim);
                break;
            case CN_RAMSTEIN_THE_GORGER:
                onRamsteinDied();
                break;
            case CN_MINDLESS_UNDEAD:
                if (m_slaughter == SlaughterState::Undead && m_undeadToCall == 0 && !isAnyAlive({ CN_MINDLESS_UNDEAD }))
                {
                    m_slaughter = SlaughterState::BlackGuards;

                    // the guards stand ready since Ramstein's death, they can die before the undead
                    if (isAnyAlive({ CN_BLACK_GUARD_SENTRY }))
                        m_blackGuardTimer.start(Minute);
                    else
                        finishSlaughter();
                }
                break;
            case CN_BLACK_GUARD_SENTRY:
                if (m_slaughter == SlaughterState::BlackGuards && !isAnyAlive({ CN_BLACK_GUARD_SENTRY }))
                    finishSlaughter();
                break;
            case CN_BARON_RIVENDARE:
                onBaronDied();
                break;
            case CN_AURIUS:
                victim->SendScriptTextChatMessage(SAY_AURIUS_DEATH);
                break;
            case CN_CRIMSON_INITIATE:
            case CN_CRIMSON_GALLANT:
            case CN_CRIMSON_GUARDSMAN:
            case CN_CRIMSON_CONJUROR:
            case CN_CRIMSON_BATTLE_MAGE:
                onDefenderDied(victim);
                break;
            case CN_BALNAZZAR:
                m_isBalnazzarDead = true;
                callScourge(ScourgeThrone);
                saveToDB();
                break;
            case CN_JARIEN:
            case CN_SOTHOS:
                if (!isAnyAlive({ CN_JARIEN, CN_SOTHOS }))
                    victim->castSpell(victim, SPELL_SUMMON_WINNER_BOX, true);
                break;
            default:
                break;
        }
    }

    void onUpdate() override
    {
        if (m_gateCheckTimer.hasElapsed())
        {
            checkGateTraps();
            m_gateCheckTimer.start(500);
        }

        updateGateTraps();
        updateBarthilas();
        updateBaronRun();
        updateSlaughter();

        if (m_auriusTimer.hasElapsed())
            callAurius();

        if (m_removeDathrohanTimer.hasElapsed())
            despawnCreatures({ CN_DATHROHAN });
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Aurius

    bool hasAuriusMedallion() const { return m_hasAuriusMedallion; }
    bool isBaronDead() const { return m_isBaronDead; }

    void onAuriusMedallion()
    {
        if (m_isBaronDead || m_hasAuriusMedallion)
            return;

        m_hasAuriusMedallion = true;
        saveToDB();
    }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t flags = 0;
        uint32_t run = 0;
        if (!(data >> flags >> m_deadBosses >> m_goneCrystals >> run))
            return;

        m_hasBarthilasFled = (flags & 0x01) != 0;
        m_isBaronDead = (flags & 0x02) != 0;
        m_hasAuriusMedallion = (flags & 0x04) != 0;
        m_isBalnazzarDead = (flags & 0x08) != 0;
        if ((flags & 0x10) != 0)
            m_slaughter = SlaughterState::Done;

        // a run does not go on after the map was unloaded
        m_run = static_cast<RunState>(run);
        if (m_run == RunState::Running)
            m_run = RunState::Failed;

        for (size_t i = 0; i < Ziggurats.size(); ++i)
            if ((m_deadBosses & (1U << i)) != 0)
                openDoor(Ziggurats[i].doorEntry);

        if (m_goneCrystals == AllCrystalsGone)
        {
            openDoor(GO_GAUNTLET_SQUARE_GATE);
            openDoor(GO_SLAUGHTER_SQUARE_GATE);
        }

        if (m_slaughter == SlaughterState::Done)
        {
            openDoor(GO_SLAUGHTER_SIDE_GATE);
            openDoor(GO_SLAUGHTERHOUSE_DOOR);
            openDoor(GO_BARON_DOOR);
        }
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        const uint32_t flags = (m_hasBarthilasFled ? 0x01 : 0) | (m_isBaronDead ? 0x02 : 0) | (m_hasAuriusMedallion ? 0x04 : 0)
            | (m_isBalnazzarDead ? 0x08 : 0) | (m_slaughter == SlaughterState::Done ? 0x10 : 0);

        data << flags << ' ' << m_deadBosses << ' ' << m_goneCrystals << ' ' << uint32_t(m_run) << ' ';
    }

private:
    enum class RunState : uint8_t
    {
        Waiting,
        Running,
        Won,
        Failed
    };

    enum class SlaughterState : uint8_t
    {
        Waiting,
        Abominations,
        Ramstein,
        Undead,
        BlackGuards,
        Done
    };

    void runTo(Creature* creature, LocationVector const& position)
    {
        creature->setMoveWalk(false);
        creature->getMovementManager()->movePoint(1, position);
        creature->SetSpawnLocation(position);
    }

    Creature* callTo(uint32_t entry, LocationVector const& from, LocationVector const& to)
    {
        Creature* creature = spawnCreatureAt(entry, from);
        if (creature != nullptr)
            runTo(creature, to);

        return creature;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Magistrate Barthilas

    void warnBaron()
    {
        if (m_hasBarthilasFled)
            return;

        Creature* barthilas = getLivingCreature(CN_MAGISTRATE_BARTHILAS);
        if (barthilas == nullptr || barthilas->isInCombat())
            return;

        m_hasBarthilasFled = true;
        yellToAll(barthilas, SAY_BARTHILAS_WARNS);
        barthilas->setMoveWalk(false);
        barthilas->getMovementManager()->movePoint(1, BarthilasFleePoint);
        m_moveBarthilasTimer.start(8000);
        saveToDB();
    }

    void updateBarthilas()
    {
        if (!m_moveBarthilasTimer.hasElapsed())
            return;

        Creature* barthilas = getLivingCreature(CN_MAGISTRATE_BARTHILAS);
        if (barthilas == nullptr || barthilas->isInCombat())
            return;

        barthilas->despawn(0, 0);
        spawnCreatureAt(CN_MAGISTRATE_BARTHILAS, BarthilasSquarePosition);
    }

    void openElderSquare()
    {
        openDoor(GO_ELDERS_SQUARE_GATE_1);
        openDoor(GO_ELDERS_SQUARE_GATE_2);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the 45 minutes of the baron

    void startBaronRun()
    {
        if (m_run != RunState::Waiting || m_isBaronDead)
            return;

        Creature* baron = getLivingCreature(CN_BARON_RIVENDARE);
        if (baron == nullptr)
            return;

        m_run = RunState::Running;
        m_runStep = 0;
        m_runTimer.start(35 * Minute);

        yellToAll(baron, SAY_BARON_RUN_START);
        if (Creature* ysida = spawnCreatureAt(CN_YSIDA_HARMON, YsidaCagePosition))
            ysida->removeNpcFlags(UNIT_NPC_FLAG_QUESTGIVER | UNIT_NPC_FLAG_GOSSIP);

        for (const auto& [guid, player] : getPlayers())
            if (player != nullptr)
                player->castSpell(player, SPELL_BARONS_ULTIMATUM, true);

        saveToDB();
    }

    void updateBaronRun()
    {
        if (!m_runTimer.hasElapsed())
            return;

        Creature* baron = getLivingCreature(CN_BARON_RIVENDARE);
        Creature* ysida = getLivingCreature(CN_YSIDA_HARMON);
        if (baron == nullptr || ysida == nullptr)
            return;

        switch (m_runStep)
        {
            case 0:
                yellToAll(baron, SAY_BARON_RUN_10_MINUTES);
                m_runTimer.start(5 * Minute);
                break;
            case 1:
                yellToAll(baron, SAY_BARON_RUN_5_MINUTES);
                m_runTimer.start(10000);
                break;
            case 2:
                yellToAll(ysida, SAY_YSIDA_5_MINUTES);
                m_runTimer.start(5 * Minute - 10000);
                break;
            case 3:
                // who has reached the baron in time may finish the fight
                if (m_isBaronFighting)
                {
                    m_runTimer.start(1000);
                    return;
                }

                m_run = RunState::Failed;
                yellToAll(baron, SAY_BARON_RUN_FAILED);
                openDoor(GO_YSIDAS_CAGE);
                ysida->getMovementManager()->movePoint(1, YsidaFreePosition);
                m_runTimer.start(8000);
                saveToDB();
                break;
            case 4:
                baron->castSpell(ysida, SPELL_BARON_SOUL_DRAIN, false);
                yellToAll(ysida, SAY_YSIDA_FAILED);
                break;
            default:
                break;
        }

        ++m_runStep;
    }

    void winBaronRun()
    {
        if (m_run != RunState::Running)
            return;

        m_run = RunState::Won;
        m_runTimer.stop();

        for (const auto& [guid, player] : getPlayers())
        {
            if (player == nullptr)
                continue;

            player->removeAllAurasById(SPELL_BARONS_ULTIMATUM);
            player->castSpell(player, SPELL_YSIDA_FREED, true);
            if (player->hasQuestInQuestLog(QUEST_DEAD_MANS_PLEA))
                sQuestMgr._OnPlayerKill(player, CN_YSIDA_HARMON, false);
        }

        openDoor(GO_YSIDAS_CAGE);
        if (Creature* ysida = getLivingCreature(CN_YSIDA_HARMON))
        {
            ysida->SendScriptTextChatMessage(SAY_YSIDA_FREED);
            ysida->addNpcFlags(UNIT_NPC_FLAG_QUESTGIVER | UNIT_NPC_FLAG_GOSSIP);
            runTo(ysida, YsidaFreePosition);
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the three ziggurats

    GameObject* getZigguratDoor(size_t index)
    {
        const auto doors = getGameObjectsSetForEntry(Ziggurats[index].doorEntry);
        return doors.empty() ? nullptr : *doors.begin();
    }

    void onZigguratBossDied(uint32_t entry)
    {
        for (size_t i = 0; i < Ziggurats.size(); ++i)
        {
            if (Ziggurats[i].bossEntry != entry)
                continue;

            m_deadBosses |= 1U << i;
            openDoor(Ziggurats[i].doorEntry);
        }

        saveToDB();
    }

    // the crystal above a ziggurat falls with the last of its acolytes
    void checkAcolytes(Creature const* deadAcolyte)
    {
        for (size_t i = 0; i < Ziggurats.size(); ++i)
        {
            GameObject const* door = getZigguratDoor(i);
            if ((m_goneCrystals & (1U << i)) != 0 || door == nullptr || !isWithin2d(deadAcolyte->GetSpawnPosition(), door->GetPosition(), AcolyteRange))
                continue;

            for (Creature const* acolyte : getCreatureSetForEntry(CN_THUZADIN_ACOLYTE))
                if (acolyte != deadAcolyte && acolyte->isAlive() && isWithin2d(acolyte->GetSpawnPosition(), door->GetPosition(), AcolyteRange))
                    return;

            m_goneCrystals |= 1U << i;

            // one of them is not in a ziggurat, he tells the others
            yellToAll(getLivingCreature(CN_THUZADIN_ACOLYTE), SAY_CRYSTAL_DESTROYED + static_cast<uint32_t>(i));

            for (Creature* crystal : getCreatureSetForEntry(CN_ASHARI_CRYSTAL))
                if (crystal->isAlive() && isWithin2d(crystal->GetSpawnPosition(), door->GetPosition(), CrystalRange))
                    crystal->castSpell(crystal, SPELL_SUICIDE, true);

            if (m_goneCrystals == AllCrystalsGone)
            {
                yellToAll(getLivingCreature(CN_BARON_RIVENDARE), SAY_BARON_ALL_CRYSTALS);
                openDoor(GO_GAUNTLET_SQUARE_GATE);
                openDoor(GO_SLAUGHTER_SQUARE_GATE);
            }

            saveToDB();
            return;
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Slaughter Square

    bool isSquareLost() { return findLivingPlayer(SquareCenter, SquareRange) == nullptr; }

    std::vector<Creature*> getAbominations()
    {
        std::vector<Creature*> abominations;
        for (const uint32_t entry : { CN_BILE_SPEWER, CN_VENOM_BELCHER })
            for (Creature* abomination : getCreatureSetForEntry(entry))
                if (abomination->isAlive() && isWithin2d(abomination->GetSpawnPosition(), SquareCenter, SquareRange))
                    abominations.push_back(abomination);

        return abominations;
    }

    void startSlaughter(Creature const* abomination)
    {
        if (m_slaughter != SlaughterState::Waiting || m_goneCrystals != AllCrystalsGone || !isWithin2d(abomination->GetSpawnPosition(), SquareCenter, SquareRange))
            return;

        m_slaughter = SlaughterState::Abominations;
        closeDoor(GO_GAUNTLET_SQUARE_GATE);
        m_abominationTimer.start(20000);
    }

    void onAbominationDied(Creature const* abomination)
    {
        startSlaughter(abomination);

        if (m_slaughter != SlaughterState::Abominations || std::ranges::any_of(getAbominations(), [abomination](Creature const* other) { return other != abomination; }))
            return;

        m_slaughter = SlaughterState::Ramstein;
        m_abominationTimer.stop();

        yellToAll(getLivingCreature(CN_BARON_RIVENDARE), SAY_BARON_RAMSTEIN);
        openDoor(GO_SLAUGHTERHOUSE_DOOR);
        m_closeSlaughterhouseTimer.start(10000);
        callTo(CN_RAMSTEIN_THE_GORGER, RamsteinPosition, SquareCenter);
    }

    void onRamsteinDied()
    {
        if (m_slaughter != SlaughterState::Ramstein)
            return;

        m_slaughter = SlaughterState::Undead;
        m_closeSlaughterhouseTimer.stop();
        openDoor(GO_SLAUGHTER_SIDE_GATE);
        closeDoor(GO_SLAUGHTERHOUSE_DOOR);

        m_undeadToCall = UndeadCount;
        m_undeadTimer.start(500);

        for (uint32_t i = 0; i < BlackGuardCount; ++i)
            spawnCreatureAt(CN_BLACK_GUARD_SENTRY, getRandomPositionNear(RamsteinPosition, 3.0f));
    }

    void finishSlaughter()
    {
        m_slaughter = SlaughterState::Done;
        yellToAll(getLivingCreature(CN_BARON_RIVENDARE), SAY_BARON_GUARDS_DEAD);
        openDoor(GO_SLAUGHTERHOUSE_DOOR);
        openDoor(GO_BARON_DOOR);
        openDoor(GO_GAUNTLET_SQUARE_GATE);
        saveToDB();
    }

    void updateSlaughter()
    {
        // one after the other comes to the gate
        if (m_abominationTimer.hasElapsed())
        {
            const auto gates = getGameObjectsSetForEntry(GO_SLAUGHTER_SQUARE_GATE);
            for (Creature* abomination : getAbominations())
            {
                if (gates.empty() || abomination->isInCombat() || isWithin2d(abomination->GetPosition(), (*gates.begin())->GetPosition(), 20.0f))
                    continue;

                abomination->getMovementManager()->movePoint(1, getRandomPositionNear((*gates.begin())->GetPosition(), 10.0f));
                break;
            }

            m_abominationTimer.start(Util::getRandomUInt(30000, 45000));
        }

        if (m_closeSlaughterhouseTimer.hasElapsed())
            closeDoor(GO_SLAUGHTERHOUSE_DOOR);

        if (m_undeadTimer.hasElapsed() && m_undeadToCall > 0)
        {
            callTo(CN_MINDLESS_UNDEAD, UndeadPosition, getRandomPositionNear(SquareCenter, 20.0f));
            if (--m_undeadToCall > 0)
                m_undeadTimer.start(400);
        }

        if (m_blackGuardTimer.hasElapsed())
        {
            openDoor(GO_SLAUGHTERHOUSE_DOOR);
            for (Creature* guard : getCreatureSetForEntry(CN_BLACK_GUARD_SENTRY))
                if (guard->isAlive() && !guard->isInCombat())
                    runTo(guard, getRandomPositionNear(SquareCenter, 10.0f));
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Baron Rivendare

    void onBaronDied()
    {
        m_isBaronDead = true;
        m_isBaronFighting = false;
        m_auriusTimer.stop();
        openDoor(GO_BARON_DOOR);
        openDoor(GO_GAUNTLET_SQUARE_GATE);
        winBaronRun();

        // he has given everything and dies, the group can still talk to him
        Creature* aurius = m_isAuriusFighting ? getLivingCreature(CN_AURIUS) : nullptr;
        if (aurius != nullptr)
        {
            aurius->SendScriptTextChatMessage(SAY_AURIUS_DEATH);
            aurius->getAIInterface()->setReactState(REACT_PASSIVE);
            aurius->stopMoving();
            aurius->setHealth(1);
            aurius->setStandState(STANDSTATE_DEAD);
            aurius->addNpcFlags(UNIT_NPC_FLAG_QUESTGIVER | UNIT_NPC_FLAG_GOSSIP);
        }

        saveToDB();
    }

    void callAurius()
    {
        Creature* baron = getLivingCreature(CN_BARON_RIVENDARE);
        Creature* kneelingAurius = getLivingCreature(CN_AURIUS);
        if (baron == nullptr || !m_isBaronFighting || kneelingAurius == nullptr || kneelingAurius->isInCombat())
            return;

        m_isAuriusFighting = true;
        kneelingAurius->despawn(0, 0);

        Creature* aurius = spawnCreatureAt(CN_AURIUS, getRandomPositionNear(baron->GetPosition(), 4.0f));
        if (aurius == nullptr)
            return;

        aurius->removeNpcFlags(UNIT_NPC_FLAG_QUESTGIVER | UNIT_NPC_FLAG_GOSSIP);
        aurius->setFaction(FACTION_AURIUS_FIGHT);
        aurius->SendScriptTextChatMessage(SAY_AURIUS_AGGRO);
        aurius->getAIInterface()->attackStartIfCan(baron);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the postboxes

    void openPostbox(GameObject const* postbox, Player* player)
    {
        if (player == nullptr || !m_openPostboxes.insert(postbox->getEntry()).second || m_openPostboxes.size() > 3)
            return;

        if (m_openPostboxes.size() == 3)
            player->castSpell(player, SPELL_SUMMON_POSTMASTER, true);

        for (uint32_t i = 0; i < 3; ++i)
            if (Creature* postman = spawnCreatureAt(CN_UNDEAD_POSTMAN, getRandomPositionNear(player->GetPosition(), 3.0f)))
                postman->getAIInterface()->attackStartIfCan(player);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the defense of the Scarlet Bastion

    static bool isDefenderOf(Creature const* defender, size_t point)
    {
        return isWithin2d(defender->GetSpawnPosition(), DefensePlaces[point].position, DefensePlaces[point].range);
    }

    std::vector<Creature*> getDefenders(size_t point, Creature const* dead)
    {
        std::vector<Creature*> defenders;
        for (const uint32_t entry : Defenders)
            for (Creature* defender : getCreatureSetForEntry(entry))
                if (defender != dead && defender->isAlive() && isDefenderOf(defender, point))
                    defenders.push_back(defender);

        return defenders;
    }

    void onDefenderDied(Creature* dead)
    {
        for (size_t point = 0; point < DefensePointCount; ++point)
        {
            if ((m_lostPoints & (1U << point)) != 0 || !isDefenderOf(dead, point) || !getDefenders(point, dead).empty())
                continue;

            m_lostPoints |= 1U << point;
            onPointLost(static_cast<DefensePoint>(point), dead);
        }
    }

    void onPointLost(DefensePoint point, Creature* dead)
    {
        switch (point)
        {
            case LastBarricade:
                fallBack(FirstBarricades, LastBarricadePosts, dead, SAY_SCARLET_BARRICADE);
                break;
            case BastionStairs:
                fallBack(LastBarricade, StairsPosts, dead, SAY_SCARLET_STAIRS);
                break;
            case Courtyard:
                spawnCreatureAt(CN_TIMMY_THE_CRUEL, TimmyPosition);
                break;
            case BastionEntrance:
                dead->SendScriptTextChatMessage(SAY_SCARLET_ENTRANCE);
                callScourge(ScourgeEntrance);
                break;
            case HallOfLights:
                callGuards({ CN_CRIMSON_GALLANT, CN_CRIMSON_GALLANT }, ScarletHallPosition, ScarletHallPosts, SAY_SCARLET_HALL_OF_LIGHTS);
                break;
            case InnerBastion1:
                dead->SendScriptTextChatMessage(SAY_SCARLET_INNER_1);
                callScourge(ScourgeInnerBastion);
                break;
            case InnerBastion2:
                callGuards({ CN_CRIMSON_MONK, CN_CRIMSON_SORCERER }, ScarletInnerPosition, ScarletInnerPosts, SAY_SCARLET_INNER_2);
                break;
            default:
                break;
        }
    }

    // up to three of those that stand in front take the place of the fallen
    void fallBack(DefensePoint from, std::array<LocationVector, 3> const& posts, Creature* dead, uint32_t textId)
    {
        const auto defenders = getDefenders(from, dead);
        if (defenders.empty())
            return;

        dead->SendScriptTextChatMessage(textId);

        size_t post = 0;
        for (Creature* defender : defenders)
        {
            if (post == posts.size())
                break;

            if (!defender->isInCombat())
                runTo(defender, posts[post++]);
        }
    }

    void callGuards(std::array<uint32_t, 2> const& entries, LocationVector const& from, std::array<LocationVector, 2> const& posts, uint32_t textId)
    {
        for (size_t i = 0; i < entries.size(); ++i)
        {
            Creature* guard = callTo(entries[i], from, posts[i]);
            if (guard != nullptr && i == 0)
                guard->SendScriptTextChatMessage(textId);
        }
    }

    void callScourge(Reinforcement const& way)
    {
        for (uint32_t i = 0; i < 5; ++i)
        {
            const bool isGuardian = i < 2 || (i == 4 && Util::checkChance(50.0f));
            callTo(isGuardian ? CN_SKELETAL_GUARDIAN : CN_SKELETAL_BERSERKER, getRandomPositionNear(way.from, 2.0f), getRandomPositionNear(way.to, 6.0f));
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the gate traps

    struct GateTrapState
    {
        EventTimer vermin;
        EventTimer open;
        EventTimer reset;
    };

    void checkGateTraps()
    {
        for (size_t i = 0; i < GateTraps.size(); ++i)
        {
            if (m_gateTraps[i].reset.isRunning())
                continue;

            const LocationVector& position = GateTraps[i].position;
            for (const auto& [guid, player] : getPlayers())
            {
                if (player == nullptr || player->isGMFlagSet())
                    continue;

                Unit const* pet = player->getPet();
                if (!isWithin2d(player->GetPosition(), position, GateTrapRange) && (pet == nullptr || !isWithin2d(pet->GetPosition(), position, GateTrapRange)))
                    continue;

                closeDoor(GateTraps[i].firstGate);
                closeDoor(GateTraps[i].secondGate);
                m_gateTraps[i].vermin.start(2000);
                m_gateTraps[i].open.start(20000);
                m_gateTraps[i].reset.start(30 * Minute);
                break;
            }
        }
    }

    void updateGateTraps()
    {
        for (size_t i = 0; i < GateTraps.size(); ++i)
        {
            m_gateTraps[i].reset.hasElapsed();

            if (m_gateTraps[i].vermin.hasElapsed())
            {
                const uint32_t entry = Vermin[Util::getRandomUInt(0, static_cast<uint32_t>(Vermin.size() - 1))];
                for (uint32_t count = 0; count < VerminCount; ++count)
                    if (Creature* animal = spawnCreatureAt(entry, getRandomPositionNear(GateTraps[i].position, 6.0f)))
                        attackNearestPlayer(animal, 30.0f);
            }

            if (m_gateTraps[i].open.hasElapsed())
            {
                openDoor(GateTraps[i].firstGate);
                openDoor(GateTraps[i].secondGate);
            }
        }
    }

    bool m_hasBarthilasFled = false;
    EventTimer m_moveBarthilasTimer;

    RunState m_run = RunState::Waiting;
    uint8_t m_runStep = 0;
    EventTimer m_runTimer;

    uint32_t m_deadBosses = 0;      // a bit for each of Ziggurats
    uint32_t m_goneCrystals = 0;

    SlaughterState m_slaughter = SlaughterState::Waiting;
    uint32_t m_undeadToCall = 0;
    EventTimer m_abominationTimer;
    EventTimer m_closeSlaughterhouseTimer;
    EventTimer m_undeadTimer;
    EventTimer m_blackGuardTimer;

    bool m_isBaronFighting = false;
    bool m_isBaronDead = false;
    bool m_hasAuriusMedallion = false;
    bool m_isAuriusFighting = false;
    EventTimer m_auriusTimer;

    std::set<uint32_t> m_openPostboxes;

    uint32_t m_lostPoints = 0;
    bool m_isBalnazzarDead = false;
    EventTimer m_removeDathrohanTimer;

    std::array<GateTrapState, GateTraps.size()> m_gateTraps;
    EventTimer m_gateCheckTimer;
};

namespace
{
    StratholmeInstanceScript* getStratholme(Object const* object)
    {
        return object != nullptr && object->getWorldMap() != nullptr ? dynamic_cast<StratholmeInstanceScript*>(object->getWorldMap()->getScript()) : nullptr;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Undead side

// Takes over one of the group and hides in the body until it is badly hurt
class BaronessAnastariAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new BaronessAnastariAI(creature); }
    explicit BaronessAnastariAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnCombatStart(Unit* /*target*/) override { m_possessTimer.start(15000); }
    void OnCombatStop(Unit* /*target*/) override { endPossession(); }
    void OnDied(Unit* /*killer*/) override { endPossession(); }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!_isInCombat())
            return;

        if (m_checkTimer.hasElapsed())
        {
            Player const* victim = getVictim();
            if (victim == nullptr || !victim->isAlive() || victim->getHealthPct() <= 50 || !getCreature()->hasAurasWithId(SPELL_POSSESS_INVISIBLE))
                endPossession();
            else
                m_checkTimer.start(1000);
        }

        if (!m_possessTimer.hasElapsed())
            return;

        m_possessTimer.start(30000);

        // never the one who holds her when somebody else is there
        Unit* target = getBestPlayerTarget(TargetFilter_NotCurrent);
        if (target == nullptr || m_checkTimer.isRunning())
            return;

        m_victim = target->getGuid();
        getCreature()->castSpell(target, SPELL_POSSESS, true);
        getCreature()->castSpell(target, SPELL_POSSESSED, true);
        getCreature()->castSpell(getCreature(), SPELL_POSSESS_INVISIBLE, true);
        m_checkTimer.start(1000);
    }

private:
    Player* getVictim()
    {
        auto* stratholme = getStratholme(getCreature());
        return stratholme != nullptr && m_victim != 0 ? stratholme->getPlayer(m_victim) : nullptr;
    }

    void endPossession()
    {
        m_checkTimer.stop();
        getCreature()->removeAllAurasById(SPELL_POSSESS_INVISIBLE);

        if (Player* victim = getVictim())
        {
            victim->removeAllAurasById(SPELL_POSSESSED);
            victim->removeAllAurasById(SPELL_POSSESS);
        }

        m_victim = 0;
    }

    uint64_t m_victim = 0;
    EventTimer m_possessTimer;
    EventTimer m_checkTimer;
};

class AuriusAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new AuriusAI(creature); }
    explicit AuriusAI(Creature* creature) : CreatureAIScript(creature) {}

    void onQuestRewarded(Player* /*player*/, QuestProperties const* quest) override
    {
        if (auto* stratholme = getStratholme(getCreature()); stratholme != nullptr && quest->id == QUEST_THE_MEDALLION_OF_FAITH)
            stratholme->onAuriusMedallion();
    }
};

class AuriusGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        uint32_t textId = GOSSIP_AURIUS;
        if (auto* stratholme = getStratholme(object); stratholme != nullptr && stratholme->hasAuriusMedallion())
            textId = stratholme->isBaronDead() ? GOSSIP_AURIUS_BARON_DEAD : GOSSIP_AURIUS_MEDALLION;

        GossipMenu menu(object->getGuid(), textId);
        sQuestMgr.FillQuestMenu(static_cast<Creature*>(object), player, menu);
        menu.sendGossipPacket(player);
    }
};

//////////////////////////////////////////////////////////////////////////////////////////
// Scarlet side

// The dreadlord takes off the mask of the Grand Crusader
class GrandCrusaderDathrohanAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new GrandCrusaderDathrohanAI(creature); }
    explicit GrandCrusaderDathrohanAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnCombatStart(Unit* /*target*/) override { sendDBChatMessage(SAY_DATHROHAN_AGGRO); }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (m_isRevealed || !isAlive() || !_isInCombat() || _getHealthPercent() > 40)
            return;

        auto* stratholme = getStratholme(getCreature());
        if (stratholme == nullptr)
            return;

        Creature* balnazzar = stratholme->spawnCreatureAt(CN_BALNAZZAR, getCreature()->GetPosition());
        if (balnazzar == nullptr)
            return;

        m_isRevealed = true;
        balnazzar->SetSpawnLocation(getCreature()->GetSpawnPosition());
        balnazzar->SendScriptTextChatMessage(SAY_BALNAZZAR_TRANSFORM);
        balnazzar->castSpell(balnazzar, SPELL_BALNAZZAR_TRANSFORM, true);
        balnazzar->castSpell(balnazzar, SPELL_TRANSFORM_STUN, true);
        if (Unit* target = getCreature()->getAIInterface()->getCurrentTarget())
            balnazzar->getAIInterface()->attackStartIfCan(target);

        despawn(0, 0);
    }

private:
    bool m_isRevealed = false;
};

class BalnazzarAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new BalnazzarAI(creature); }
    explicit BalnazzarAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnDied(Unit* /*killer*/) override { sendDBChatMessage(SAY_BALNAZZAR_DEATH); }
};

// Calls three riflemen again and again
class CannonMasterWilleyAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new CannonMasterWilleyAI(creature); }
    explicit CannonMasterWilleyAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnCombatStart(Unit* /*target*/) override { m_riflemanTimer.start(15000); }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!_isInCombat() || !m_riflemanTimer.hasElapsed())
            return;

        m_riflemanTimer.start(30000);
        for (uint32_t i = 0; i < 3; ++i)
            if (Creature* rifleman = summonCreature(CN_CRIMSON_RIFLEMAN, DungeonEventScript::getRandomPositionNear(getCreature()->GetPosition(), 8.0f), TIMED_OR_DEAD_DESPAWN, 60000))
                if (Unit* target = getCreature()->getAIInterface()->getCurrentTarget())
                    rifleman->getAIInterface()->attackStartIfCan(target);
    }

private:
    EventTimer m_riflemanTimer;
};

//////////////////////////////////////////////////////////////////////////////////////////
// Streets

// Freed with Egan's Blaster
class RestlessSoulAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new RestlessSoulAI(creature); }
    explicit RestlessSoulAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnHitBySpell(uint32_t spellId, Unit* caster) override
    {
        if (spellId != SPELL_EGANS_BLASTER || m_isFreed || caster == nullptr || !caster->isPlayer())
            return;

        if (!static_cast<Player*>(caster)->hasQuestInQuestLog(QUEST_THE_RESTLESS_SOULS))
            return;

        m_isFreed = true;
        m_freeTimer.start(1000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        auto* stratholme = getStratholme(getCreature());
        if (!m_freeTimer.hasElapsed() || stratholme == nullptr)
            return;

        if (Creature* soul = stratholme->spawnCreatureAt(CN_FREED_SOUL, getCreature()->GetPosition()))
        {
            // not every one of them speaks
            if (const uint32_t line = Util::getRandomUInt(0, 6); line < 4)
                soul->SendScriptTextChatMessage(SAY_FREED_SOUL + line);

            soul->despawn(60000, 0);
        }

        for (const auto& [guid, player] : stratholme->getPlayers())
            if (player != nullptr && player->getDistance(getCreature()) < CreditRange && player->hasQuestInQuestLog(QUEST_THE_RESTLESS_SOULS))
                sQuestMgr._OnPlayerKill(player, CN_RESTLESS_SOUL, false);

        despawn(0, 0);
    }

private:
    static constexpr float CreditRange = 75.0f;

    bool m_isFreed = false;
    EventTimer m_freeTimer;
};

// The dead citizens answer to gestures, the blaster shows the soul in them
class DeadCitizenAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new DeadCitizenAI(creature); }
    explicit DeadCitizenAI(Creature* creature) : CreatureAIScript(creature) {}

    void InitOrReset() override
    {
        if (!getCreature()->hasAurasWithId(SPELL_INCORPOREAL_DEFENSE))
            getCreature()->castSpell(getCreature(), SPELL_INCORPOREAL_DEFENSE, true);
    }

    void OnHitBySpell(uint32_t spellId, Unit* /*caster*/) override
    {
        if (spellId != SPELL_EGANS_BLASTER || m_isFreed)
            return;

        m_isFreed = true;
        getCreature()->castSpell(getCreature(), SPELL_SOUL_FREED, false);
        setRooted(true);
        _setMeleeDisabled(true);
        m_soulTimer.start(5000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_soulTimer.hasElapsed())
            return;

        getCreature()->castSpell(getCreature(), SPELL_SUMMON_FREED_SOUL, true);
        despawn(0, 0);
    }

    void OnEmote(Player* player, EmoteType emote) override
    {
        if (!isAlive() || m_isFreed)
            return;

        switch (static_cast<uint32_t>(emote))
        {
            case TEXTEMOTE_DANCE:
                getCreature()->getAIInterface()->enterEvadeMode();
                break;
            case TEXTEMOTE_RUDE:
                if (getCreature()->getDistance(player) < 5.0f)
                    getCreature()->castSpell(player, SPELL_SLAP, false);
                else
                    getCreature()->emote(EMOTE_ONESHOT_RUDE);
                break;
            case TEXTEMOTE_WAVE:
                getCreature()->emote(EMOTE_ONESHOT_WAVE);
                break;
            case TEXTEMOTE_BOW:
                getCreature()->emote(EMOTE_ONESHOT_BOW);
                break;
            case TEXTEMOTE_KISS:
                getCreature()->emote(EMOTE_ONESHOT_FLEX);
                break;
            default:
                break;
        }
    }

private:
    bool m_isFreed = false;
    EventTimer m_soulTimer;
};

void SetupStratholme(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_STRATHOLME, &StratholmeInstanceScript::Create);

    mgr->register_creature_script(CN_BARONESS_ANASTARI, &BaronessAnastariAI::Create);
    mgr->register_creature_script(CN_AURIUS, &AuriusAI::Create);
    mgr->register_creature_gossip(CN_AURIUS, new AuriusGossip());

    mgr->register_creature_script(CN_DATHROHAN, &GrandCrusaderDathrohanAI::Create);
    mgr->register_creature_script(CN_BALNAZZAR, &BalnazzarAI::Create);
    mgr->register_creature_script(CN_CANNON_MASTER_WILLEY, &CannonMasterWilleyAI::Create);

    mgr->register_creature_script(CN_RESTLESS_SOUL, &RestlessSoulAI::Create);
    mgr->register_creature_script(CN_SPECTRAL_CITIZEN, &DeadCitizenAI::Create);
    mgr->register_creature_script(CN_GHOSTLY_CITIZEN, &DeadCitizenAI::Create);
}
