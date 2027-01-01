/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "DungeonEventScript.h"
#include "Instance_BlackrockDepths.h"

#include "Management/Gossip/GossipMenu.hpp"
#include "Management/Gossip/GossipScript.hpp"
#include "Management/ObjectMgr.hpp"
#include "Management/QuestMgr.h"
#include "Management/QuestProperties.hpp"
#include "Management/Skill.hpp"
#include "Movement/MovementDefines.h"
#include "Movement/MovementManager.h"
#include "Movement/WaypointManager.h"
#include "Server/Script/CreatureAIScript.hpp"
#include "Server/Script/EscortAIScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Spell/Spell.hpp"
#include "Storage/MySQLDataStore.hpp"

#include <array>
#include <numbers>
#include <sstream>

using namespace BlackrockDepths;

namespace
{
    // Ring of Law
    const LocationVector ArenaCenter = { 595.78f, -188.65f, -54.0f };
    const LocationVector GrimstonePosition = { 625.559f, -205.618f, -52.735f, 2.609f };
    const LocationVector ArenaMobPosition = { 608.960f, -235.322f, -53.907f, 1.857f };
    const LocationVector ArenaBossPosition = { 644.300f, -175.989f, -53.739f, 3.418f };
    constexpr float ArenaFightRange = 60.0f;
    constexpr float ArenaCrowdRange = 69.0f;

    const std::array<LocationVector, 6> GrimstoneWay =
    {{
        { 604.803f, -191.082f, -54.0586f },
        { 604.073f, -222.107f, -52.7438f },
        { 621.4f, -214.499f, -52.8145f },
        { 601.301f, -198.557f, -53.9503f },
        { 631.818f, -180.548f, -52.6548f },
        { 627.39f, -201.076f, -52.6929f }
    }};

    struct ArenaMob
    {
        uint32_t entry;
        uint32_t count;
    };

    constexpr std::array<ArenaMob, 6> ArenaMobs = {{ { 8925, 4 }, { 8926, 2 }, { 8927, 5 }, { 8928, 3 }, { 8933, 3 }, { 8932, 7 } }};
    constexpr std::array<uint32_t, 6> ArenaBosses = { 9027, 9028, 9029, 9030, 9031, 9032 };
    constexpr std::array<uint32_t, 8> TheldrenTeam = { 16049, 16050, 16051, 16052, 16053, 16054, 16055, 16058 };
    constexpr uint32_t TheldrenTeamSize = 4;
    constexpr uint32_t TheldrenKillCredit = 16166;
    constexpr std::array<uint32_t, 7> ArenaCrowd = { 8893, 8894, 8895, 8896, 8902, 8904, 8916 };

    // Vault
    const LocationVector VaultPosition = { 821.905f, -338.382f, -50.134f, 3.787f };
    constexpr float VaultRange = 30.0f;
    constexpr uint32_t AllCoffersOpen = 0xFFF;

    // Tomb of the Seven, in the order they fight
    constexpr std::array<uint32_t, 7> TombDwarves = { CN_ANGERREL, CN_SEETHREL, CN_DOPEREL, CN_GLOOMREL, CN_VILEREL, CN_HATEREL, CN_DOOMREL };
    constexpr uint32_t NextDwarfMs = 30000;

    // Grim Guzzler
    constexpr uint32_t AlesForRocknot = 3;
    constexpr uint32_t KegCount = 3;
    const LocationVector HurleyPosition = { 856.0867f, -149.7469f, -49.6719f, 0.0595f };
    const LocationVector BarPatrolPosition = { 872.7059f, -232.5491f, -43.7525f, 2.069f };
    const LocationVector BarPatrolGoal = { 865.5645f, -219.7471f, -43.7033f };
    const std::array<LocationVector, 2> PhalanxWay = {{ { 847.848f, -230.067f, -43.614f }, { 868.122f, -223.884f, -43.695f } }};
    constexpr float PhalanxFacing = 2.06059f;

    // Bridge
    const std::array<LocationVector, 2> BridgeGuards = {{ { 642.3660f, -274.5155f, -43.10918f, 0.471f }, { 740.1137f, -283.3448f, -42.75082f, 2.862f } }};
    const LocationVector BridgeMiddle = { 685.89f, -279.73f, -43.19f };

    void walkPath(Creature* creature, uint32_t pathId)
    {
        if (WaypointPath* path = sWaypointMgr->getCustomScriptWaypointPath(pathId))
            creature->getMovementManager()->movePath(*path, false);
    }

    void talk(Creature* creature, uint32_t textId, Unit* target = nullptr)
    {
        if (creature != nullptr)
            creature->SendScriptTextChatMessage(textId, target);
    }
}

class BlackrockDepthsInstanceScript : public DungeonEventScript
{
public:
    explicit BlackrockDepthsInstanceScript(WorldMap* pMapMgr)
        : DungeonEventScript(pMapMgr, { GO_SPECTRAL_CHALICE, GO_CHEST_OF_THE_SEVEN, GO_ARENA_SPOILS })
    {
        openDoor(GO_ARENA_GATE_ENTRANCE);
        openDoor(GO_TOMB_ENTRANCE);
        setObjectUsable(GO_SECRET_SAFE, false);
    }

    static InstanceScript* Create(WorldMap* pMapMgr) { return new BlackrockDepthsInstanceScript(pMapMgr); }

    //////////////////////////////////////////////////////////////////////////////////////////
    // hooks

    void OnAreaTrigger(Player* player, uint32_t areaTriggerId) override
    {
        if (player == nullptr || player->isGMFlagSet())
            return;

        switch (areaTriggerId)
        {
            case AT_RING_OF_LAW:
                if (m_arena == EventState::Waiting && spawnCreatureAt(CN_GRIMSTONE, GrimstonePosition) != nullptr)
                    m_arena = EventState::Running;
                break;
            case AT_SHADOWFORGE_BRIDGE:
                callBridgeGuards(player);
                break;
            default:
                break;
        }
    }

    void OnGameObjectActivate(GameObject* gameObject, Player* player) override
    {
        const uint32_t entry = gameObject->getEntry();
        if (entry >= GO_RELIC_COFFER_DOOR_1 && entry <= GO_RELIC_COFFER_DOOR_11)
        {
            onCofferOpened(entry - GO_RELIC_COFFER_DOOR_1);
            return;
        }

        switch (entry)
        {
            case GO_RELIC_COFFER_DOOR_12:
                onCofferOpened(11);
                break;
            case GO_BRAZIER_1:
            case GO_BRAZIER_2:
                lightBrazier(entry);
                break;
            case GO_THUNDERBREW_KEG:
                breakKeg(gameObject);
                break;
            case GO_DARK_IRON_ALE_MUG:
            case GO_GRIM_GUZZLER_BOAR:
                onBarTheft(player);
                break;
            case GO_CELL_DOOR_JAZ:
                openCell(CN_OGRABISI, SAY_OGRABISI_CELL);
                openCell(CN_JAZ, 0);
                break;
            case GO_CELL_DOOR_SHILL:
                openCell(CN_SHILL_DINGER, SAY_SHILL_CELL);
                break;
            case GO_CELL_DOOR_CREST:
                openCell(CN_CREST_KILLER, SAY_CREST_CELL);
                break;
            default:
                break;
        }
    }

    void OnCreatureEnterCombat(Creature* creature, Unit* /*target*/) override
    {
        if (creature->getEntry() != CN_MAGMUS || m_isMagmusDead)
            return;

        m_hasMagmusFought = true;
        closeDoor(GO_GOLEM_DOOR_NORTH);
        closeDoor(GO_GOLEM_DOOR_SOUTH);
    }

    void OnCreatureLeaveCombat(Creature* creature) override
    {
        const uint32_t entry = creature->getEntry();
        if (entry == CN_MAGMUS)
        {
            openDoor(GO_GOLEM_DOOR_NORTH);
            openDoor(GO_GOLEM_DOOR_SOUTH);
            return;
        }

        if (m_tomb == EventState::Running && isTombDwarf(entry) && findLivingPlayer(creature->GetPosition(), 60.0f) == nullptr)
            resetTomb();
    }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr)
            return;

        const uint32_t entry = victim->getEntry();
        if (isTombDwarf(entry))
        {
            onTombDwarfDied(entry);
            return;
        }

        switch (entry)
        {
            case CN_WARBRINGER_CONSTRUCT:
            case CN_WATCHER_DOOMGRIP:
                checkVault();
                break;
            case CN_MAGMUS:
                m_isMagmusDead = true;
                openGolemRoom();
                openDoor(GO_THRONE_ROOM_DOOR);
                saveToDB();
                break;
            case CN_RIBBLY_SCREWSPIGOT:
                callBarPatrol(10000);
                break;
            case CN_PLUGGER_SPAZZRING:
                onPluggerDied();
                break;
            default:
                break;
        }
    }

    void onUpdate() override
    {
        if (m_tomb == EventState::Running && m_dwarfTimer.hasElapsed())
            callNextDwarf();

        if (m_barPatrolTimer.hasElapsed())
            sendBarPatrol();

        if (m_barPatrolTalkTimer.hasElapsed())
        {
            Creature* officer = getCreatureByGuid(WoWGuid(m_barPatrolOfficer));
            talk(officer, m_hasPatrolSpoken ? SAY_PATROL_2 : SAY_PATROL_1);
            if (!m_hasPatrolSpoken)
            {
                m_hasPatrolSpoken = true;
                m_barPatrolTalkTimer.start(2000);
            }
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Ring of Law

    void callTheldren()
    {
        if (m_arena != EventState::Done)
            m_isTheldrenCalled = true;
    }

    bool isTheldrenCalled() const { return m_isTheldrenCalled; }

    void finishArena(bool isWon)
    {
        closeDoor(GO_ARENA_GATE_MOBS);
        closeDoor(GO_ARENA_GATE_BOSS);
        openDoor(GO_ARENA_GATE_ENTRANCE);

        if (!isWon)
        {
            m_arena = EventState::Waiting;
            return;
        }

        m_arena = EventState::Done;
        openDoor(GO_ARENA_GATE_EXIT);
        calmCrowd();

        if (m_isTheldrenCalled)
        {
            showObjects(GO_ARENA_SPOILS);
            for (const auto& [guid, player] : mInstance->getPlayers())
                if (player != nullptr && player->hasQuestInQuestLog(QUEST_THE_CHALLENGE))
                    sQuestMgr._OnPlayerKill(player, TheldrenKillCredit, false);
        }

        saveToDB();
    }

    void cheerCrowd()
    {
        forEachInCrowd([](Creature* creature)
        {
            if (Util::checkChance(25.0f))
                creature->emote(EMOTE_ONESHOT_CHEER);
        });
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Tomb of the Seven

    bool canStartTomb() const { return m_tomb == EventState::Waiting; }

    void startTomb()
    {
        if (!canStartTomb())
            return;

        m_tomb = EventState::Running;
        m_nextDwarf = 0;
        closeDoor(GO_TOMB_ENTRANCE);
        callNextDwarf();
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Iron Hall

    bool hasMagmusFought() const { return m_hasMagmusFought; }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Grim Guzzler

    enum class BarDoor : uint8_t
    {
        Closed,
        Blown,          // by Rocknot and the big keg
        UsedByLovers,
        OpenedByPhalanx
    };

    BarDoor getBarDoor() const { return m_barDoor; }

    void openBarDoor(BarDoor reason)
    {
        if (m_barDoor != BarDoor::Closed)
            return;

        m_barDoor = reason;
        setObjectState(GO_BAR_DOOR, reason == BarDoor::Blown ? GO_STATE_ALTERNATIVE_OPEN : GO_STATE_OPEN);
        saveToDB();
    }

    void angerPatrons(bool isAttack)
    {
        bool hasSpoken = false;
        for (const uint32_t entry : { CN_GRIM_PATRON, CN_GUZZLING_PATRON, CN_HAMMERED_PATRON })
        {
            for (Creature* patron : getCreatureSetForEntry(entry))
            {
                if (!patron->isAlive())
                    continue;

                if (!hasSpoken || Util::checkChance(10.0f))
                {
                    talk(patron, SAY_PATRON_ANGRY + Util::getRandomUInt(0, 2));
                    hasSpoken = true;
                }

                if (isAttack)
                {
                    patron->setStandState(STANDSTATE_STAND);
                    patron->setEmoteState(EMOTE_ONESHOT_NONE);
                    patron->setFaction(FACTION_DARK_IRON);
                }
            }
        }
    }

    bool isPatrolCalled() const { return m_isBarPatrolCalled; }

    void callBarPatrol(uint32_t delayMs)
    {
        if (m_isBarPatrolCalled)
            return;

        m_isBarPatrolCalled = true;
        m_barPatrolTimer.start(delayMs);
    }

    void releasePhalanx();

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t arena = 0;
        uint32_t tomb = 0;
        uint32_t vault = 0;
        uint32_t golemRoom = 0;
        uint32_t magmus = 0;
        uint32_t barDoor = 0;
        if (!(data >> arena >> tomb >> vault >> golemRoom >> magmus >> barDoor))
            return;

        if (arena != 0)
        {
            m_arena = EventState::Done;
            openDoor(GO_ARENA_GATE_EXIT);
        }

        if (tomb != 0)
        {
            m_tomb = EventState::Done;
            openDoor(GO_TOMB_EXIT);
            showObjects(GO_CHEST_OF_THE_SEVEN);
        }

        if (vault != 0)
        {
            m_vault = EventState::Done;
            openVault();
        }

        m_isMagmusDead = magmus != 0;
        if (golemRoom != 0 || m_isMagmusDead)
            openGolemRoom();

        if (m_isMagmusDead)
            openDoor(GO_THRONE_ROOM_DOOR);

        if (barDoor != 0)
        {
            m_barDoor = static_cast<BarDoor>(barDoor);
            setObjectState(GO_BAR_DOOR, m_barDoor == BarDoor::Blown ? GO_STATE_ALTERNATIVE_OPEN : GO_STATE_OPEN);
        }
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        data << uint32_t(m_arena == EventState::Done) << ' ' << uint32_t(m_tomb == EventState::Done) << ' '
             << uint32_t(m_vault == EventState::Done) << ' ' << uint32_t(m_isGolemRoomOpen) << ' '
             << uint32_t(m_isMagmusDead) << ' ' << uint32_t(m_barDoor) << ' ';
    }

private:
    enum class EventState : uint8_t
    {
        Waiting,
        Running,
        Done
    };

    //////////////////////////////////////////////////////////////////////////////////////////
    // Ring of Law

    template<typename Function>
    void forEachInCrowd(Function function)
    {
        for (const uint32_t entry : ArenaCrowd)
            for (Creature* creature : getCreatureSetForEntry(entry))
                if (creature->isAlive() && creature->getDistance(ArenaCenter) <= ArenaCrowdRange && creature->GetPositionZ() > ArenaCenter.z + 5.0f)
                    function(creature);
    }

    // who has seen the champion fall leaves the group alone
    void calmCrowd()
    {
        forEachInCrowd([](Creature* creature) { creature->setFaction(FACTION_NEUTRAL); });
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Vault

    void onCofferOpened(uint32_t index)
    {
        if (m_vault != EventState::Waiting)
            return;

        m_openCoffers |= 1U << index;
        if (m_openCoffers != AllCoffersOpen)
            return;

        m_vault = EventState::Running;

        for (Creature* construct : getVaultConstructs())
        {
            construct->removeAllAurasById(SPELL_STONED);
            attackNearestPlayer(construct, 60.0f);
        }

        if (Creature* doomgrip = spawnCreatureAt(CN_WATCHER_DOOMGRIP, VaultPosition))
            attackNearestPlayer(doomgrip, 60.0f);
    }

    std::vector<Creature*> getVaultConstructs()
    {
        std::vector<Creature*> constructs;
        for (Creature* construct : getCreatureSetForEntry(CN_WARBRINGER_CONSTRUCT))
            if (construct->isAlive() && construct->getDistance(VaultPosition) < VaultRange)
                constructs.push_back(construct);

        return constructs;
    }

    void checkVault()
    {
        if (m_vault != EventState::Running || getLivingCreature(CN_WATCHER_DOOMGRIP) != nullptr || !getVaultConstructs().empty())
            return;

        m_vault = EventState::Done;
        openVault();
        saveToDB();
    }

    void openVault()
    {
        openDoor(GO_SECRET_DOOR);
        setObjectUsable(GO_SECRET_SAFE, true);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Tomb of the Seven

    static bool isTombDwarf(uint32_t entry) { return entry >= CN_HATEREL && entry <= CN_DOPEREL; }

    void callNextDwarf()
    {
        while (m_nextDwarf < TombDwarves.size())
        {
            Creature* dwarf = getLivingCreature(TombDwarves[m_nextDwarf++]);
            if (dwarf == nullptr)
                continue;

            m_dwarfFactions.try_emplace(dwarf->getEntry(), dwarf->getFactionTemplate());
            dwarf->setFaction(FACTION_TOMB_DWARF);
            dwarf->removeUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT);
            attackNearestPlayer(dwarf, 100.0f);

            if (m_nextDwarf < TombDwarves.size())
                m_dwarfTimer.start(NextDwarfMs);
            return;
        }
    }

    void onTombDwarfDied(uint32_t entry)
    {
        if (m_tomb != EventState::Running)
            return;

        if (entry == CN_DOOMREL)
        {
            m_tomb = EventState::Done;
            m_dwarfTimer.stop();
            openDoor(GO_TOMB_ENTRANCE);
            openDoor(GO_TOMB_EXIT);
            showObjects(GO_CHEST_OF_THE_SEVEN);
            saveToDB();
        }
        else if (m_nextDwarf > 0 && TombDwarves[m_nextDwarf - 1] == entry)
        {
            callNextDwarf();
        }
    }

    void resetTomb()
    {
        m_tomb = EventState::Waiting;
        m_dwarfTimer.stop();
        openDoor(GO_TOMB_ENTRANCE);

        for (const auto& [entry, faction] : m_dwarfFactions)
            for (Creature* dwarf : getCreatureSetForEntry(entry))
                dwarf->setFaction(faction);

        for (Creature* doomrel : getCreatureSetForEntry(CN_DOOMREL))
            doomrel->addNpcFlags(UNIT_NPC_FLAG_GOSSIP);

        respawnCreatures({ CN_ANGERREL, CN_SEETHREL, CN_DOPEREL, CN_GLOOMREL, CN_VILEREL, CN_HATEREL });
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Iron Hall

    void lightBrazier(uint32_t entry)
    {
        m_litBraziers |= entry == GO_BRAZIER_1 ? 1 : 2;
        if (m_litBraziers != 3 || m_isGolemRoomOpen)
            return;

        openGolemRoom();
        yellToAll(getLivingCreature(CN_MAGMUS), SAY_MAGMUS_INTRO);
        saveToDB();
    }

    void openGolemRoom()
    {
        m_isGolemRoomOpen = true;
        openDoor(GO_GOLEM_DOOR_NORTH);
        openDoor(GO_GOLEM_DOOR_SOUTH);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Grim Guzzler

    void breakKeg(GameObject* keg)
    {
        m_brokenKegs.insert(keg->getGuid());
        if (m_brokenKegs.size() < KegCount || m_hasHurleyCome)
            return;

        Creature* hurley = spawnCreatureAt(CN_HURLEY_BLACKBREATH, HurleyPosition);
        if (hurley == nullptr)
            return;

        m_hasHurleyCome = true;
        for (uint32_t i = 0; i < 3; ++i)
            if (Creature* crony = spawnCreatureAt(CN_BLACKBREATH_CRONY, getRandomPositionNear(HurleyPosition, 1.5f)))
                crony->getMovementManager()->moveFollow(hurley, 2.0f, ChaseAngle(std::numbers::pi_v<float> + (static_cast<float>(i) - 1.0f) * 0.7f));
    }

    void onBarTheft(Player* player);
    void onPluggerDied();

    void sendBarPatrol()
    {
        openBarDoor(BarDoor::OpenedByPhalanx);

        for (const uint32_t entry : { CN_BLAZING_FIREGUARD, CN_ANVILRAGE_OFFICER, CN_ANVILRAGE_OFFICER })
        {
            Creature* guard = spawnCreatureAt(entry, getRandomPositionNear(BarPatrolPosition, 1.5f));
            if (guard == nullptr)
                continue;

            guard->getMovementManager()->movePoint(1, getRandomPositionNear(BarPatrolGoal, 2.0f));
            guard->SetSpawnLocation(BarPatrolGoal);

            if (entry == CN_ANVILRAGE_OFFICER)
                m_barPatrolOfficer = guard->getGuid();
        }

        m_barPatrolTalkTimer.start(4000);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Jail and bridge

    void openCell(uint32_t entry, uint32_t textId)
    {
        Creature* prisoner = getLivingCreature(entry);
        if (prisoner == nullptr || prisoner->getFactionTemplate() == FACTION_DARK_IRON)
            return;

        if (textId != 0)
            talk(prisoner, textId);

        prisoner->setFaction(FACTION_DARK_IRON);
        prisoner->removeUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT);
        attackNearestPlayer(prisoner, 30.0f);
    }

    void callBridgeGuards(Player* player)
    {
        if (m_hasBridgeAlarm || getLivingCreature(CN_PYROMANCER_LOREGRAIN) == nullptr)
            return;

        m_hasBridgeAlarm = true;
        for (const LocationVector& position : BridgeGuards)
        {
            Creature* guard = spawnCreatureAt(CN_ANVILRAGE_GUARDSMAN, position);
            if (guard == nullptr)
                continue;

            talk(guard, SAY_GUARD_AGGRO, player);
            guard->getMovementManager()->movePoint(1, BridgeMiddle);
            guard->SetSpawnLocation(BridgeMiddle);
        }
    }

    EventState m_arena = EventState::Waiting;
    bool m_isTheldrenCalled = false;

    EventState m_vault = EventState::Waiting;
    uint32_t m_openCoffers = 0;

    EventState m_tomb = EventState::Waiting;
    size_t m_nextDwarf = 0;
    EventTimer m_dwarfTimer;
    std::map<uint32_t, uint32_t> m_dwarfFactions;

    uint8_t m_litBraziers = 0;
    bool m_isGolemRoomOpen = false;
    bool m_hasMagmusFought = false;
    bool m_isMagmusDead = false;

    BarDoor m_barDoor = BarDoor::Closed;
    std::set<uint64_t> m_brokenKegs;
    bool m_hasHurleyCome = false;
    bool m_isBarPatrolCalled = false;
    bool m_hasPatrolSpoken = false;
    uint64_t m_barPatrolOfficer = 0;
    EventTimer m_barPatrolTimer;
    EventTimer m_barPatrolTalkTimer;

    bool m_hasBridgeAlarm = false;
};

// Common part of the creatures that act in one of the events
class BlackrockDepthsAI : public CreatureAIScript
{
public:
    explicit BlackrockDepthsAI(Creature* creature) : CreatureAIScript(creature) {}

protected:
    BlackrockDepthsInstanceScript* getDungeon() { return dynamic_cast<BlackrockDepthsInstanceScript*>(getInstanceScript()); }

    void setOutOfFights(bool apply)
    {
        setReactState(apply ? REACT_PASSIVE : REACT_AGGRESSIVE);
        if (apply)
            getCreature()->addUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT | UNIT_FLAG_IGNORE_CREATURE_COMBAT);
        else
            getCreature()->removeUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT | UNIT_FLAG_IGNORE_CREATURE_COMBAT);
    }
};

//////////////////////////////////////////////////////////////////////////////////////////
// Ring of Law

// Holds the trial: two waves of beasts, then a champion
class HighJusticeGrimstoneAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new HighJusticeGrimstoneAI(creature); }
    explicit HighJusticeGrimstoneAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnLoad() override
    {
        setOutOfFights(true);
        getCreature()->setMoveWalk(true);
        m_stepTimer.start(1000);
    }

    void OnReachWP(uint32_t type, uint32_t id) override
    {
        if (type != POINT_MOTION_TYPE)
            return;

        switch (id)
        {
            case 1:
                sendDBChatMessage(SAY_GRIMSTONE_WATCH);
                m_stepTimer.start(5000);
                break;
            case 2:
                sendDBChatMessage(SAY_GRIMSTONE_UNLEASH);
                m_stepTimer.start(7000);
                break;
            case 4:
                sendDBChatMessage(SAY_GRIMSTONE_PUNISHMENT);
                m_stepTimer.start(100);
                break;
            case 5:
                sendDBChatMessage(SAY_GRIMSTONE_RIDDANCE);
                m_stepTimer.start(5000);
                break;
            case 6:
                despawn(1000, 0);
                break;
            default:
                break;
        }
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (getDungeon() == nullptr)
            return;

        if (m_stepTimer.hasElapsed())
            runStep();

        if (m_checkTimer.hasElapsed())
            checkFight();
    }

private:
    enum Step : uint8_t
    {
        StepSentence,
        StepToBeastGate,
        StepOpenBeastGate,
        StepLeave,
        StepFirstWave,
        StepSecondWave,
        StepReturn,
        StepToBossGate,
        StepOpenBossGate,
        StepLeaveAgain,
        StepChampion,
        StepEnd
    };

    void runStep()
    {
        switch (m_step++)
        {
            case StepSentence:
                getCreature()->castSpell(getCreature(), SPELL_ASHCROMBE_TELEPORT_IN, true);
                sendDBChatMessage(SAY_GRIMSTONE_SENTENCE);
                getDungeon()->closeDoor(GO_ARENA_GATE_ENTRANCE);
                getDungeon()->cheerCrowd();
                walkTo(1);
                break;
            case StepToBeastGate:
                walkTo(2);
                break;
            case StepOpenBeastGate:
                openGate(GO_ARENA_GATE_MOBS, SPELL_ARENA_FLASH_1, SPELL_ARENA_FLASH_2);
                m_stepTimer.start(3000);
                break;
            case StepLeave:
            case StepLeaveAgain:
                getCreature()->castSpell(getCreature(), SPELL_ASHCROMBE_TELEPORT_OUT, true);
                m_stepTimer.start(2500);
                break;
            case StepFirstWave:
                getCreature()->setVisible(false);
                walkTo(3);
                m_mob = &ArenaMobs[Util::getRandomUInt(0, static_cast<uint32_t>(ArenaMobs.size() - 1))];
                callWave();
                m_stepTimer.start(16000);
                m_checkTimer.start(2000);
                break;
            case StepSecondWave:
                callWave();
                break;
            case StepReturn:
                sendDBChatMessage(SAY_GRIMSTONE_THOUGHT_DONE);
                getCreature()->setVisible(true);
                getCreature()->castSpell(getCreature(), SPELL_ASHCROMBE_TELEPORT_IN, true);
                getDungeon()->closeDoor(GO_ARENA_GATE_MOBS);
                walkTo(4);
                break;
            case StepToBossGate:
                walkTo(5);
                break;
            case StepOpenBossGate:
                openGate(GO_ARENA_GATE_BOSS, SPELL_ARENA_FLASH_3, SPELL_ARENA_FLASH_4);
                m_stepTimer.start(5000);
                break;
            case StepChampion:
                getCreature()->setVisible(false);
                callChampion();
                m_checkTimer.start(2000);
                break;
            case StepEnd:
                getDungeon()->finishArena(true);
                walkTo(6);
                break;
            default:
                break;
        }
    }

    void walkTo(uint32_t point) { getMovementManager()->movePoint(point, GrimstoneWay[point - 1]); }

    void openGate(uint32_t gate, uint32_t firstFlash, uint32_t secondFlash)
    {
        getCreature()->castSpell(getCreature(), firstFlash, true);
        getCreature()->castSpell(getCreature(), secondFlash, true);
        getDungeon()->openDoor(gate);
    }

    void callFighter(uint32_t entry, LocationVector const& position)
    {
        Creature* fighter = getDungeon()->spawnCreatureAt(entry, DungeonEventScript::getRandomPositionNear(position, 2.0f));
        if (fighter == nullptr)
            return;

        fighter->SetSpawnLocation(ArenaCenter);
        m_fighters.push_back(fighter->getGuid());

        if (Player* player = getDungeon()->findLivingPlayer(ArenaCenter, ArenaFightRange))
            fighter->getAIInterface()->attackStartIfCan(player);
        else
            fighter->getMovementManager()->movePoint(1, ArenaCenter);
    }

    void callWave()
    {
        for (uint32_t i = 0; i < m_mob->count; ++i)
            callFighter(m_mob->entry, ArenaMobPosition);
    }

    void callChampion()
    {
        if (!getDungeon()->isTheldrenCalled())
        {
            callFighter(ArenaBosses[Util::getRandomUInt(0, static_cast<uint32_t>(ArenaBosses.size() - 1))], ArenaBossPosition);
            return;
        }

        callFighter(CN_THELDREN, ArenaBossPosition);

        auto team = TheldrenTeam;
        for (uint32_t i = 0; i < TheldrenTeamSize; ++i)
        {
            std::swap(team[i], team[Util::getRandomUInt(i, static_cast<uint32_t>(team.size() - 1))]);
            callFighter(team[i], ArenaBossPosition);
        }
    }

    void checkFight()
    {
        if (getDungeon()->findLivingPlayer(ArenaCenter, ArenaFightRange) == nullptr)
        {
            for (const uint64_t guid : m_fighters)
                if (Creature* fighter = getDungeon()->getCreatureByGuid(WoWGuid(guid)))
                    fighter->despawn(500, 0);

            m_stepTimer.stop();
            getDungeon()->finishArena(false);
            despawn(1000, 0);
            return;
        }

        // the second wave is still to come
        const bool isAnyLeft = m_step == StepSecondWave || std::ranges::any_of(m_fighters, [this](uint64_t guid)
        {
            Creature* fighter = getDungeon()->getCreatureByGuid(WoWGuid(guid));
            return fighter != nullptr && fighter->isAlive();
        });

        if (isAnyLeft)
        {
            m_checkTimer.start(2000);
            return;
        }

        m_fighters.clear();
        m_stepTimer.start(5000);
    }

    uint8_t m_step = StepSentence;
    EventTimer m_stepTimer;
    EventTimer m_checkTimer;
    ArenaMob const* m_mob = nullptr;
    std::vector<uint64_t> m_fighters;
};

// The banner that calls Theldren and his team
bool SummonTheldren(uint8_t /*effectIndex*/, Spell* spell)
{
    Player* player = spell->getPlayerCaster();
    if (player == nullptr || player->getWorldMap() == nullptr)
        return true;

    if (auto* dungeon = dynamic_cast<BlackrockDepthsInstanceScript*>(player->getWorldMap()->getScript()))
        dungeon->callTheldren();

    return true;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Tomb of the Seven

class DoomrelGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        GossipMenu menu(object->getGuid(), GOSSIP_DOOMREL);
        if (auto* dungeon = getDungeon(object); dungeon != nullptr && dungeon->canStartTomb())
            menu.addItem(GOSSIP_ICON_CHAT, 0, 1, "Your bondage is at an end, Doom'rel.  I challenge you!");

        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t id, const char* /*enteredCode*/, uint32_t /*gossipId*/) override
    {
        GossipMenu::senGossipComplete(player);

        auto* dungeon = getDungeon(object);
        if (id != 1 || dungeon == nullptr || !dungeon->canStartTomb())
            return;

        auto* doomrel = static_cast<Creature*>(object);
        doomrel->removeNpcFlags(UNIT_NPC_FLAG_GOSSIP);
        talk(doomrel, SAY_DOOMREL_CHALLENGED, player);
        dungeon->startTomb();
    }

private:
    static BlackrockDepthsInstanceScript* getDungeon(Object* object)
    {
        return object->isCreature() && object->getWorldMap() != nullptr ? dynamic_cast<BlackrockDepthsInstanceScript*>(object->getWorldMap()->getScript()) : nullptr;
    }
};

// Teaches miners to smelt dark iron for a price
class GloomrelGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        const bool canLearn = player->getSkillLineCurrent(SKILL_MINING) >= RequiredMining && !player->hasSpell(SPELL_SMELT_DARK_IRON);
        const bool hasPaid = player->hasQuestFinished(QUEST_THE_SPECTRAL_CHALICE);

        GossipMenu menu(object->getGuid(), canLearn && hasPaid ? GOSSIP_GLOOMREL_PAID : GOSSIP_GLOOMREL);
        if (canLearn && hasPaid)
            menu.addItem(GOSSIP_ICON_CHAT, 0, OptionLearn, "I have payed your price, Gloom'rel.  Now, teach me your secrets!");
        else if (canLearn)
            menu.addItem(GOSSIP_ICON_CHAT, 0, OptionAsk, "Gloom'rel, tell me your secrets!");

        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t id, const char* /*enteredCode*/, uint32_t /*gossipId*/) override
    {
        if (id == OptionLearn)
        {
            GossipMenu::senGossipComplete(player);
            static_cast<Creature*>(object)->castSpell(player, SPELL_TEACH_SMELT_DARK_IRON, true);
            return;
        }

        if (object->getWorldMap() != nullptr)
            if (auto* dungeon = dynamic_cast<BlackrockDepthsInstanceScript*>(object->getWorldMap()->getScript()))
                dungeon->showObjects(GO_SPECTRAL_CHALICE);

        GossipMenu menu(object->getGuid(), GOSSIP_GLOOMREL_PRICE);
        menu.sendGossipPacket(player);
    }

private:
    static constexpr uint32_t RequiredMining = 230;
    static constexpr uint32_t OptionAsk = 1;
    static constexpr uint32_t OptionLearn = 2;
};

//////////////////////////////////////////////////////////////////////////////////////////
// Iron Hall

// The statues along the hall, they spit fire from the moment Magmus fights
class IronhandGuardianAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new IronhandGuardianAI(creature); }
    explicit IronhandGuardianAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnLoad() override
    {
        setReactState(REACT_PASSIVE);
        setRooted(true);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (getDungeon() == nullptr || !getDungeon()->hasMagmusFought())
            return;

        if (!m_isAwake)
        {
            m_isAwake = true;
            getCreature()->removeAllAurasById(SPELL_STONED);
            getCreature()->castSpell(getCreature(), SPELL_STONED_CHANNEL, true);
            m_flameTimer.start(Util::getRandomUInt(4000, 30000));
        }

        if (m_flameTimer.hasElapsed())
        {
            getCreature()->castSpell(getCreature(), SPELL_GOUT_OF_FLAME, true);
            m_flameTimer.start(Util::getRandomUInt(20000, 40000));
        }
    }

private:
    bool m_isAwake = false;
    EventTimer m_flameTimer;
};

//////////////////////////////////////////////////////////////////////////////////////////
// Grim Guzzler

// Guards the door of the bar
class PhalanxAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new PhalanxAI(creature); }
    explicit PhalanxAI(Creature* creature) : BlackrockDepthsAI(creature)
    {
        addAISpell(SPELL_THUNDERCLAP, 50.0f, TARGET_SELF, 0, 10);
        addAISpell(SPELL_MIGHTY_BLOW, 50.0f, TARGET_ATTACKING, 0, 10);
        addAISpell(SPELL_FIREBALL_VOLLEY, 50.0f, TARGET_SELF, 0, 15)->setMinMaxPercentHp(0.0f, 51.0f);
    }

    void release()
    {
        if (m_isReleased || !isAlive())
            return;

        m_isReleased = true;
        getMovementManager()->movePoint(1, PhalanxWay[0]);
    }

    void OnReachWP(uint32_t type, uint32_t id) override
    {
        if (type != POINT_MOTION_TYPE)
            return;

        if (id == 1)
            m_walkTimer.start(100);
        else if (id == 2)
            guardDoor();
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (m_walkTimer.hasElapsed())
            getMovementManager()->movePoint(2, PhalanxWay[1]);
    }

private:
    void guardDoor()
    {
        LocationVector post = PhalanxWay[1];
        post.o = PhalanxFacing;
        getCreature()->SetSpawnLocation(post);
        getCreature()->setFacingTo(PhalanxFacing);
        sendDBChatMessage(SAY_PHALANX_AGGRO);

        auto* dungeon = getDungeon();
        const bool isPluggerAlive = dungeon != nullptr && dungeon->getLivingCreature(CN_PLUGGER_SPAZZRING) != nullptr;
        getCreature()->setFaction(isPluggerAlive ? FACTION_DARK_IRON : FACTION_PHALANX_BAR_FIGHT);

        if (dungeon == nullptr)
            return;

        if (!isPluggerAlive)
            dungeon->callBarPatrol(10000);

        dungeon->attackNearestPlayer(getCreature(), 40.0f);
    }

    bool m_isReleased = false;
    EventTimer m_walkTimer;
};

void BlackrockDepthsInstanceScript::releasePhalanx()
{
    if (Creature* phalanx = getLivingCreature(CN_PHALANX))
        if (auto* ai = dynamic_cast<PhalanxAI*>(phalanx->GetScript()))
            ai->release();
}

// Three ales are enough to have him shoot a keg at the door. With the love potion
// he leaves the bar with Mistress Nagmara instead.
class PrivateRocknotAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new PrivateRocknotAI(creature); }
    explicit PrivateRocknotAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    bool isBusy() const { return m_isBusy; }

    void onQuestRewarded(Player* /*player*/, QuestProperties const* quest) override
    {
        if (quest->id != QUEST_ROCKNOTS_ALE || m_isBusy || getDungeon() == nullptr)
            return;

        sendDBChatMessage(SAY_ROCKNOT_GOT_ALE);

        if (getDungeon()->getBarDoor() != BlackrockDepthsInstanceScript::BarDoor::Closed)
            return;

        if (++m_ales < AlesForRocknot)
        {
            m_cheerTimer.start(1500);
            return;
        }

        m_ales = 0;
        m_isBusy = true;
        sendDBChatMessage(SAY_ROCKNOT_MORE_ALE);
        getCreature()->setMoveWalk(true);
        walkPath(getCreature(), PATH_ROCKNOT_KEGS);
    }

    void leaveWithNagmara()
    {
        m_isBusy = true;
        getCreature()->setMoveWalk(true);
        walkPath(getCreature(), PATH_ROCKNOT_LOVERS);
    }

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId == PATH_ROCKNOT_LOVERS)
        {
            if (nodeId == LoversDoorPoint && getDungeon() != nullptr)
                getDungeon()->openBarDoor(BlackrockDepthsInstanceScript::BarDoor::UsedByLovers);
            return;
        }

        if (pathId != PATH_ROCKNOT_KEGS)
            return;

        switch (nodeId)
        {
            case 3:
                sendDBChatMessage(SAY_ROCKNOT_KEG_1);
                break;
            case 4:
            case 5:
                sendDBChatMessage(SAY_ROCKNOT_KEG_2);
                break;
            case 6:
                sendDBChatMessage(SAY_ROCKNOT_KEG_1);
                break;
            case 7:
                getCreature()->emote(EMOTE_ONESHOT_KICK);
                m_kegTimer.start(2000);
                break;
            case 9:
                m_isBusy = false;
                break;
            default:
                break;
        }
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        auto* dungeon = getDungeon();
        if (dungeon == nullptr)
            return;

        if (m_cheerTimer.hasElapsed())
            getCreature()->emote(EMOTE_ONESHOT_CHEER);

        if (m_kegTimer.hasElapsed())
        {
            dungeon->openDoor(GO_KEG_SHOTGUN);
            m_doorTimer.start(1000);
        }

        if (m_doorTimer.hasElapsed())
        {
            dungeon->openBarDoor(BlackrockDepthsInstanceScript::BarDoor::Blown);
            sendDBChatMessage(SAY_ROCKNOT_KEG_3);
            if (GameObject* trap = findNearestGameObject(GO_KEG_TRAP, 50.0f))
                trap->CastSpell(getCreature()->getGuid(), KegTrapSpell);
            m_reactTimer.start(5000);
        }

        if (m_reactTimer.hasElapsed())
        {
            dungeon->releasePhalanx();
            dungeon->angerPatrons(false);
        }
    }

private:
    static constexpr uint32_t LoversDoorPoint = 8;
    static constexpr uint32_t KegTrapSpell = 15252;

    bool m_isBusy = false;
    uint32_t m_ales = 0;
    EventTimer m_cheerTimer;
    EventTimer m_kegTimer;
    EventTimer m_doorTimer;
    EventTimer m_reactTimer;
};

class MistressNagmaraAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new MistressNagmaraAI(creature); }
    explicit MistressNagmaraAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void onQuestRewarded(Player* /*player*/, QuestProperties const* quest) override
    {
        if (quest->id == QUEST_THE_LOVE_POTION)
            courtRocknot();
    }

    void courtRocknot()
    {
        auto* rocknot = getRocknot();
        if (m_step != StepNone || rocknot == nullptr || rocknot->isBusy())
            return;

        getCreature()->removeNpcFlags(UNIT_NPC_FLAG_GOSSIP | UNIT_NPC_FLAG_QUESTGIVER);
        rocknot->getCreature()->removeNpcFlags(UNIT_NPC_FLAG_QUESTGIVER);
        follow(rocknot->getCreature());
        m_step = StepGoToRocknot;
        m_stepTimer.start(1000);
    }

    bool isCourting() const { return m_step != StepNone; }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_stepTimer.hasElapsed())
            return;

        auto* rocknot = getRocknot();
        if (rocknot == nullptr)
            return;

        Creature* lover = rocknot->getCreature();
        switch (m_step)
        {
            case StepGoToRocknot:
                if (getCreature()->getDistance(lover) > 5.0f)
                {
                    m_stepTimer.start(1000);
                    return;
                }

                lover->setFacingToObject(getCreature());
                sendDBChatMessage(SAY_NAGMARA_1);
                nextStep(5000);
                break;
            case StepTalk:
                sendDBChatMessage(SAY_NAGMARA_2);
                nextStep(4000);
                break;
            case StepPotion:
                getCreature()->castSpell(lover, SPELL_NAGMARA_LOVE_POTION, false);
                nextStep(5000);
                break;
            case StepLeave:
                rocknot->leaveWithNagmara();
                follow(lover);
                nextStep(1000);
                break;
            case StepWalk:
                if (lover->getDistance(LoversPlace) > 5.0f)
                {
                    m_stepTimer.start(1000);
                    return;
                }

                nextStep(5000);
                break;
            case StepFace:
                getMovementManager()->clear();
                getCreature()->setFacingToObject(lover);
                lover->setFacingToObject(getCreature());
                nextStep(4000);
                break;
            case StepKiss:
                sendDBChatMessage(EMOTE_NAGMARA_KISS);
                talk(lover, EMOTE_ROCKNOT_KISS);
                getCreature()->castSpell(getCreature(), SPELL_NAGMARA_ROCKNOT, false);
                lover->castSpell(lover, SPELL_NAGMARA_ROCKNOT, false);
                m_stepTimer.start(12000);
                break;
            default:
                break;
        }
    }

private:
    enum Step : uint8_t
    {
        StepNone,
        StepGoToRocknot,
        StepTalk,
        StepPotion,
        StepLeave,
        StepWalk,
        StepFace,
        StepKiss
    };

    PrivateRocknotAI* getRocknot()
    {
        Creature* rocknot = getDungeon() != nullptr ? getDungeon()->getLivingCreature(CN_PRIVATE_ROCKNOT) : nullptr;
        return rocknot != nullptr ? dynamic_cast<PrivateRocknotAI*>(rocknot->GetScript()) : nullptr;
    }

    void follow(Creature* creature) { getMovementManager()->moveFollow(creature, 2.0f, ChaseAngle(0.0f)); }

    void nextStep(uint32_t delayMs)
    {
        m_step = static_cast<Step>(m_step + 1);
        m_stepTimer.start(delayMs);
    }

    inline static const LocationVector LoversPlace = { 878.1779f, -222.0662f, -49.96714f };

    Step m_step = StepNone;
    EventTimer m_stepTimer;
};

class MistressNagmaraGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        auto* nagmara = getNagmara(object);
        const bool canSendAway = nagmara != nullptr && !nagmara->isCourting() && player->hasQuestFinished(QUEST_THE_LOVE_POTION);

        GossipMenu menu(object->getGuid(), canSendAway ? GOSSIP_NAGMARA_POTION : GOSSIP_NAGMARA);
        sQuestMgr.FillQuestMenu(static_cast<Creature*>(object), player, menu);
        if (canSendAway)
            menu.addItem(GOSSIP_ICON_CHAT, 0, 1, "Why don't you and Rocknot go find somewhere private...");

        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t id, const char* /*enteredCode*/, uint32_t /*gossipId*/) override
    {
        GossipMenu::senGossipComplete(player);

        if (auto* nagmara = getNagmara(object); nagmara != nullptr && id == 1)
            nagmara->courtRocknot();
    }

private:
    static MistressNagmaraAI* getNagmara(Object* object)
    {
        return object->isCreature() ? dynamic_cast<MistressNagmaraAI*>(static_cast<Creature*>(object)->GetScript()) : nullptr;
    }
};

// The innkeeper, takes three thefts before he fights
class PluggerSpazzringAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new PluggerSpazzringAI(creature); }
    explicit PluggerSpazzringAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnLoad() override { m_talkTimer.start(Util::getRandomUInt(10000, 20000)); }

    void onTheft(Player* thief)
    {
        if (!isAlive() || m_isAngry)
            return;

        if (++m_thefts < 3)
            sendDBChatMessage(SAY_PLUGGER_WARNING + Util::getRandomUInt(0, 2), thief);
        else
            becomeHostile(SAY_PLUGGER_ANGRY + Util::getRandomUInt(0, 1), thief);
    }

    void OnHitBySpell(uint32_t spellId, Unit* caster) override
    {
        if (spellId != SPELL_PICK_POCKET || m_isAngry || caster == nullptr || !caster->isPlayer())
            return;

        m_pickPocket = caster->getGuid();
        m_robbedTimer.start(5000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (m_robbedTimer.hasElapsed())
            becomeHostile(SAY_PLUGGER_ROBBED, getDungeon() != nullptr ? getDungeon()->getPlayer(m_pickPocket) : nullptr);

        if (m_talkTimer.hasElapsed())
        {
            if (!_isInCombat() && !m_isAngry)
                sendDBChatMessage(SAY_PLUGGER_BAR + Util::getRandomUInt(0, 3));

            m_talkTimer.start(Util::getRandomUInt(10000, 20000));
        }
    }

private:
    void becomeHostile(uint32_t textId, Player* target)
    {
        if (m_isAngry || !isAlive())
            return;

        m_isAngry = true;
        sendDBChatMessage(textId, target);
        getCreature()->setFaction(FACTION_DARK_IRON);

        if (target != nullptr)
            getCreature()->getAIInterface()->attackStartIfCan(target);
        else if (getDungeon() != nullptr)
            getDungeon()->attackNearestPlayer(getCreature(), 30.0f);
    }

    uint32_t m_thefts = 0;
    bool m_isAngry = false;
    uint64_t m_pickPocket = 0;
    EventTimer m_talkTimer;
    EventTimer m_robbedTimer;
};

void BlackrockDepthsInstanceScript::onBarTheft(Player* player)
{
    if (Creature* plugger = getLivingCreature(CN_PLUGGER_SPAZZRING))
        if (auto* ai = dynamic_cast<PluggerSpazzringAI*>(plugger->GetScript()))
            ai->onTheft(player);
}

void BlackrockDepthsInstanceScript::onPluggerDied()
{
    angerPatrons(true);

    if (Creature* rocknot = getLivingCreature(CN_PRIVATE_ROCKNOT))
    {
        auto* ai = dynamic_cast<PrivateRocknotAI*>(rocknot->GetScript());
        if (ai == nullptr || !ai->isBusy())
        {
            talk(rocknot, SAY_ROCKNOT_LEAVES);
            rocknot->despawn(1500, 0);
        }
    }

    if (Creature* nagmara = getLivingCreature(CN_MISTRESS_NAGMARA))
    {
        auto* ai = dynamic_cast<MistressNagmaraAI*>(nagmara->GetScript());
        if (ai == nullptr || !ai->isCourting())
        {
            nagmara->castSpell(nagmara, SPELL_NAGMARA_VANISH, true);
            nagmara->despawn(1000, 0);
        }
    }

    releasePhalanx();
}

// The guests have a good time as long as nobody disturbs them
class BarPatronAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new BarPatronAI(creature); }
    explicit BarPatronAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnLoad() override { m_emoteTimer.start(Util::getRandomUInt(1000, 50000)); }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_emoteTimer.hasElapsed())
            return;

        constexpr std::array<EmoteType, 6> emotes =
        {
            EMOTE_ONESHOT_EXCLAMATION, EMOTE_ONESHOT_CHEER, EMOTE_ONESHOT_CHEER, EMOTE_ONESHOT_LAUGH, EMOTE_ONESHOT_LAUGH, EMOTE_ONESHOT_LAUGH
        };

        if (isAlive() && !_isInCombat() && getCreature()->getFactionTemplate() != FACTION_DARK_IRON)
            getCreature()->emote(emotes[Util::getRandomUInt(0, static_cast<uint32_t>(emotes.size() - 1))]);

        m_emoteTimer.start(Util::getRandomUInt(5000, 50000));
    }

private:
    EventTimer m_emoteTimer;
};

// Comes when his kegs were broken
class HurleyBlackbreathAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new HurleyBlackbreathAI(creature); }
    explicit HurleyBlackbreathAI(Creature* creature) : BlackrockDepthsAI(creature)
    {
        addAISpell(SPELL_DRUNKEN_RAGE, 100.0f, TARGET_SELF, 0, 60)->setMinMaxPercentHp(0.0f, 31.0f);
    }

    void OnLoad() override
    {
        setOutOfFights(true);
        walkPath(getCreature(), PATH_HURLEY);
    }

    // the two parties in the bar leave each other alone
    bool canAttackTarget(Unit* target) override
    {
        return target->getEntry() != CN_RIBBLY_SCREWSPIGOT && target->getEntry() != CN_RIBBLYS_CRONY;
    }

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId != PATH_HURLEY)
            return;

        if (nodeId == 2)
        {
            sendDBChatMessage(SAY_HURLEY_KEGS);
        }
        else if (nodeId == 6)
        {
            getCreature()->SetSpawnLocation(getCreature()->GetPosition());
            setOutOfFights(false);
            if (getDungeon() != nullptr)
                getDungeon()->attackNearestPlayer(getCreature(), 30.0f);
        }
    }

    void OnCombatStart(Unit* target) override { sendDBChatMessage(SAY_HURLEY_AGGRO, target); }
};

//////////////////////////////////////////////////////////////////////////////////////////
// Jail Break

// Takes up his gear in the supply room and opens the cells on the way out
class MarshalWindsorAI : public EscortAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new MarshalWindsorAI(creature); }
    explicit MarshalWindsorAI(Creature* creature) : EscortAIScript(creature) {}

    void onQuestAccept(Player* player, QuestProperties const* quest) override
    {
        if (quest->id != QUEST_JAIL_BREAK || !startEscort(player, quest->id, PATH_WINDSOR, FACTION_WINDSOR))
            return;

        m_wait = WaitingFor::Nothing;
        m_isDughalFree = false;
        m_isTobiasFree = false;
    }

    void OnCombatStart(Unit* target) override
    {
        if (isEscortActive())
            sendDBChatMessage(SAY_WINDSOR_AGGRO + Util::getRandomUInt(0, 2), Util::checkChance(50.0f) ? static_cast<Unit*>(getEscortPlayer()) : target);
    }

    void onEscortPoint(uint32_t pointId) override
    {
        auto* dungeon = dynamic_cast<BlackrockDepthsInstanceScript*>(getInstanceScript());
        if (dungeon == nullptr)
            return;

        switch (pointId)
        {
            case 1:
                say(SAY_WINDSOR_START);
                break;
            case 7:
                say(SAY_WINDSOR_CELL_DUGHAL);
                waitFor(WaitingFor::Dughal, CN_DUGHAL_STORMWING);
                break;
            case 9:
                say(SAY_WINDSOR_DUGHAL_FREE);
                break;
            case 14:
                say(SAY_WINDSOR_SUPPLY_1);
                break;
            case 16:
                dungeon->openDoor(GO_SUPPLY_ROOM_DOOR);
                break;
            case 18:
                say(SAY_WINDSOR_SUPPLY_2);
                break;
            case 20:
                dungeon->openDoor(GO_SUPPLY_CRATE);
                break;
            case 21:
                putOnGear();
                break;
            case 22:
                getCreature()->castSpell(getCreature(), SPELL_WINDSORS_FRENZY, true);
                say(SAY_WINDSOR_SUPPLY_3);
                break;
            case 23:
                say(SAY_WINDSOR_SUPPLY_4);
                break;
            case 30:
                say(SAY_WINDSOR_JAZ_1);
                waitFor(WaitingFor::Jaz, CN_JAZ);
                break;
            case 32:
                say(SAY_WINDSOR_JAZ_2);
                break;
            case 35:
                say(SAY_WINDSOR_SHILL_1);
                waitFor(WaitingFor::Shill, CN_SHILL_DINGER);
                break;
            case 37:
                say(SAY_WINDSOR_SHILL_2);
                break;
            case 38:
                say(SAY_WINDSOR_SHILL_3);
                break;
            case 45:
                say(SAY_WINDSOR_CREST_1);
                waitFor(WaitingFor::Crest, CN_CREST_KILLER);
                break;
            case 47:
                say(SAY_WINDSOR_CREST_2);
                break;
            case 49:
                say(SAY_WINDSOR_TOBIAS_1);
                waitFor(WaitingFor::Tobias, CN_TOBIAS_SEECHER);
                break;
            case 51:
                say(SAY_WINDSOR_TOBIAS_2);
                break;
            case 57:
                say(SAY_WINDSOR_EXIT);
                break;
            case 58:
                say(SAY_WINDSOR_END);
                finishEscort();
                despawn(10000, 60000);
                break;
            default:
                break;
        }
    }

    void AIUpdate(unsigned long timePassed) override
    {
        EscortAIScript::AIUpdate(timePassed);

        if (m_wait == WaitingFor::Nothing || _isInCombat() || !isConditionMet())
            return;

        m_wait = WaitingFor::Nothing;
        getCreature()->resumeMovement();
    }

    bool isWaitingForDughal() const { return m_wait == WaitingFor::Dughal; }
    bool isWaitingForTobias() const { return m_wait == WaitingFor::Tobias; }
    void onDughalFreed() { m_isDughalFree = true; }
    void onTobiasFreed() { m_isTobiasFree = true; }

private:
    enum class WaitingFor : uint8_t
    {
        Nothing,
        Dughal,
        Jaz,
        Shill,
        Crest,
        Tobias
    };

    void say(uint32_t textId) { sendDBChatMessage(textId, getEscortPlayer()); }

    void waitFor(WaitingFor what, uint32_t prisonerEntry)
    {
        getCreature()->pauseMovement();
        m_wait = what;

        if (Creature* prisoner = findNearestCreature(prisonerEntry, 50.0f))
            getCreature()->setFacingToObject(prisoner);
    }

    bool isConditionMet()
    {
        auto* dungeon = dynamic_cast<BlackrockDepthsInstanceScript*>(getInstanceScript());
        if (dungeon == nullptr)
            return true;

        switch (m_wait)
        {
            case WaitingFor::Dughal:
                return m_isDughalFree || dungeon->getLivingCreature(CN_DUGHAL_STORMWING) == nullptr;
            case WaitingFor::Jaz:
                return !dungeon->isAnyAlive({ CN_JAZ, CN_OGRABISI });
            case WaitingFor::Shill:
                return !dungeon->isAnyAlive({ CN_SHILL_DINGER });
            case WaitingFor::Crest:
                return !dungeon->isAnyAlive({ CN_CREST_KILLER });
            case WaitingFor::Tobias:
                return m_isTobiasFree || dungeon->getLivingCreature(CN_TOBIAS_SEECHER) == nullptr;
            default:
                return true;
        }
    }

    // the same man in his plate armor, the quest stays with him
    void putOnGear()
    {
        if (CreatureProperties const* properties = sMySQLStore.getCreatureProperties(CN_REGINALD_WINDSOR))
            getCreature()->setDisplayId(properties->Male_DisplayID);
    }

    WaitingFor m_wait = WaitingFor::Nothing;
    bool m_isDughalFree = false;
    bool m_isTobiasFree = false;
};

// Dughal Stormwing and Tobias Seecher, they run off once they are out of their cells
class JailPrisonerAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new JailPrisonerAI(creature); }
    explicit JailPrisonerAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    bool isDughal() { return getCreature()->getEntry() == CN_DUGHAL_STORMWING; }

    MarshalWindsorAI* getWindsor()
    {
        Creature* windsor = getDungeon() != nullptr ? getDungeon()->getLivingCreature(CN_MARSHAL_WINDSOR) : nullptr;
        return windsor != nullptr ? dynamic_cast<MarshalWindsorAI*>(windsor->GetScript()) : nullptr;
    }

    bool canBeFreed()
    {
        auto* windsor = getWindsor();
        return windsor != nullptr && m_nextPoint == 0 && (isDughal() ? windsor->isWaitingForDughal() : windsor->isWaitingForTobias());
    }

    void setFree(Player* player)
    {
        if (!canBeFreed())
            return;

        getCreature()->removeNpcFlags(UNIT_NPC_FLAG_GOSSIP);
        if (isDughal())
        {
            sendDBChatMessage(SAY_DUGHAL_FREE, player);
            getWindsor()->onDughalFreed();
        }
        else
        {
            sendDBChatMessage(SAY_TOBIAS_FREE_1 + Util::getRandomUInt(0, 1), player);
            getWindsor()->onTobiasFreed();
        }

        m_walkTimer.start(500);
    }

    void OnReachWP(uint32_t type, uint32_t /*id*/) override
    {
        if (type == POINT_MOTION_TYPE)
            m_walkTimer.start(50);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_walkTimer.hasElapsed())
            return;

        static const std::vector<LocationVector> DughalWay =
        {
            { 280.42f, -82.86f, -77.12f }, { 287.64f, -87.01f, -76.79f }, { 354.63f, -64.95f, -67.53f }
        };
        static const std::vector<LocationVector> TobiasWay =
        {
            { 549.21f, -281.07f, -75.27f }, { 554.39f, -267.39f, -73.68f }, { 533.59f, -249.38f, -67.04f }, { 519.44f, -217.02f, -59.34f }, { 506.55f, -153.49f, -62.34f }
        };

        std::vector<LocationVector> const& way = isDughal() ? DughalWay : TobiasWay;
        if (m_nextPoint >= way.size())
        {
            despawn(500, 0);
            return;
        }

        LocationVector const& position = way[m_nextPoint++];
        getMovementManager()->movePoint(static_cast<uint32_t>(m_nextPoint), position);
    }

private:
    size_t m_nextPoint = 0;
    EventTimer m_walkTimer;
};

class JailPrisonerGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        auto* prisoner = getPrisoner(object);
        const bool isDughal = object->getEntry() == CN_DUGHAL_STORMWING;

        GossipMenu menu(object->getGuid(), isDughal ? GOSSIP_DUGHAL : GOSSIP_TOBIAS);
        if (prisoner != nullptr && prisoner->canBeFreed())
            menu.addItem(GOSSIP_ICON_CHAT, 0, 1, isDughal ? "You're free, Dughal!  Get out of here!" : "Get out of here, Tobias, you're free!");

        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t id, const char* /*enteredCode*/, uint32_t /*gossipId*/) override
    {
        GossipMenu::senGossipComplete(player);

        if (auto* prisoner = getPrisoner(object); prisoner != nullptr && id == 1)
            prisoner->setFree(player);
    }

private:
    static JailPrisonerAI* getPrisoner(Object* object)
    {
        return object->isCreature() ? dynamic_cast<JailPrisonerAI*>(static_cast<Creature*>(object)->GetScript()) : nullptr;
    }
};

//////////////////////////////////////////////////////////////////////////////////////////
// Bosses

// The runes on the floor send burning spirits that give him strength
class AmbassadorFlamelashAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new AmbassadorFlamelashAI(creature); }
    explicit AmbassadorFlamelashAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnCombatStart(Unit* target) override
    {
        setRunes(GO_STATE_OPEN);
        for (EventTimer& timer : m_runeTimers)
            timer.start(Util::getRandomUInt(1000, 10000));

        if (m_hasCalledGuards)
            return;

        m_hasCalledGuards = true;
        for (LocationVector const& position : FireguardPositions)
            if (Creature* guard = summonCreature(CN_BLAZING_FIREGUARD, position, DEAD_DESPAWN))
                guard->getAIInterface()->attackStartIfCan(target);
    }

    void OnCombatStop(Unit* /*target*/) override { endFight(); }
    void OnDied(Unit* /*killer*/) override { endFight(); }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!_isInCombat())
            return;

        for (uint32_t i = 0; i < m_runeTimers.size(); ++i)
        {
            if (!m_runeTimers[i].hasElapsed())
                continue;

            if (GameObject* rune = findNearestGameObject(GO_DWARF_RUNE_1 + i, 80.0f))
                if (Creature* spirit = summonCreature(CN_BURNING_SPIRIT, rune->GetPosition(), DEAD_DESPAWN))
                    m_spirits.push_back(spirit->getGuid());

            m_runeTimers[i].start(Util::getRandomUInt(15000, 30000));
        }

        std::erase_if(m_spirits, [this](uint64_t guid) { return moveSpirit(guid); });
    }

private:
    // true when the spirit is no longer needed
    bool moveSpirit(uint64_t guid)
    {
        Creature* spirit = getDungeon() != nullptr ? getDungeon()->getCreatureByGuid(WoWGuid(guid)) : nullptr;
        if (spirit == nullptr || !spirit->isAlive())
            return true;

        if (spirit->getDistance(getCreature()) <= 5.0f)
        {
            spirit->castSpell(getCreature(), SPELL_BURNING_SPIRIT, true);
            spirit->despawn(500, 0);
            return true;
        }

        if (spirit->getMovementManager()->getCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
        {
            spirit->getAIInterface()->setReactState(REACT_PASSIVE);
            spirit->setMoveWalk(true);
            spirit->getMovementManager()->moveFollow(getCreature(), 1.0f, ChaseAngle(0.0f));
        }

        return false;
    }

    void setRunes(GameObjectState state)
    {
        if (getDungeon() != nullptr)
            for (uint32_t i = 0; i < m_runeTimers.size(); ++i)
                getDungeon()->setObjectState(GO_DWARF_RUNE_1 + i, state);
    }

    void endFight()
    {
        setRunes(GO_STATE_CLOSED);
        for (const uint64_t guid : m_spirits)
            if (Creature* spirit = getDungeon() != nullptr ? getDungeon()->getCreatureByGuid(WoWGuid(guid)) : nullptr)
                spirit->despawn(500, 0);

        m_spirits.clear();
    }

    inline static const std::array<LocationVector, 4> FireguardPositions =
    {{
        { 919.21f, -231.029f, -50.1755f, 5.655f },
        { 913.883f, -236.914f, -49.8527f, 6.039f },
        { 924.225f, -256.302f, -49.8526f, 1.169f },
        { 932.524f, -252.475f, -49.8526f, 1.710f }
    }};

    bool m_hasCalledGuards = false;
    std::array<EventTimer, 7> m_runeTimers;
    std::vector<uint64_t> m_spirits;
};

// Calls his reserve when he is losing
class GeneralAngerforgeAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new GeneralAngerforgeAI(creature); }
    explicit GeneralAngerforgeAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnCombatStop(Unit* /*target*/) override
    {
        m_hasAlarmed = false;
        m_alarmTimer.stop();
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!_isInCombat())
            return;

        if (!m_hasAlarmed && _getHealthPercent() < 30)
        {
            m_hasAlarmed = true;
            sendDBChatMessage(EMOTE_ANGERFORGE_ALARM);
            m_alarmTimer.start(1);
        }

        if (m_alarmTimer.hasElapsed())
        {
            callReserve(CN_ANVILRAGE_RESERVIST, 8);
            callReserve(CN_ANVILRAGE_MEDIC, 2);
            m_alarmTimer.start(180000);
        }
    }

private:
    void callReserve(uint32_t entry, uint32_t count)
    {
        static const LocationVector ReservePosition = { 717.343f, 22.116f, -45.4321f, 3.14f };

        for (uint32_t i = 0; i < count; ++i)
            if (Creature* soldier = summonCreature(entry, DungeonEventScript::getRandomPositionNear(ReservePosition, 2.0f), TIMED_OR_DEAD_DESPAWN, 180000))
                if (Unit* target = getCreature()->getAIInterface()->getCurrentTarget())
                    soldier->getAIInterface()->attackStartIfCan(target);
    }

    bool m_hasAlarmed = false;
    EventTimer m_alarmTimer;
};

class EmperorThaurissanAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new EmperorThaurissanAI(creature); }
    explicit EmperorThaurissanAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnCombatStart(Unit* /*target*/) override { sendDBChatMessage(SAY_EMPEROR_AGGRO + Util::getRandomUInt(0, 2)); }
    void OnTargetDied(Unit* /*target*/) override { sendDBChatMessage(SAY_EMPEROR_SLAY); }

    // he mocks the group for every few senators that fall
    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_senatorTimer.hasElapsed() && m_senatorTimer.isRunning())
            return;

        if (getDungeon() == nullptr || !isAlive())
            return;

        uint32_t deadSenators = 0;
        for (Creature const* senator : getDungeon()->getCreatureSetForEntry(CN_SHADOWFORGE_SENATOR))
            deadSenators += senator->isAlive() ? 0 : 1;

        if (deadSenators > m_deadSenators && !_isInCombat())
        {
            sendDBChatMessage(SAY_EMPEROR_SENATOR + Util::getRandomUInt(0, 3));
            m_senatorTimer.start(30000);
        }
        else
        {
            m_senatorTimer.start(2000);
        }

        m_deadSenators = deadSenators;
    }

    // the princess is free of his spell
    void OnDied(Unit* /*killer*/) override
    {
        Creature* moira = getDungeon() != nullptr ? getDungeon()->getLivingCreature(CN_PRINCESS_MOIRA) : nullptr;
        if (moira == nullptr)
            return;

        moira->setFaction(FACTION_MOIRA_FREED);
        moira->getAIInterface()->enterEvadeMode();
        moira->castSpell(moira, SPELL_PRINCESS_PORTAL, true);
    }

private:
    uint32_t m_deadSenators = 0;
    EventTimer m_senatorTimer;
};

// Stays with her emperor and heals him, never fights with her fists. For a group that
// has already brought her story to its end, the high priestess stands in her place.
class PrincessMoiraAI : public BlackrockDepthsAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new PrincessMoiraAI(creature); }
    explicit PrincessMoiraAI(Creature* creature) : BlackrockDepthsAI(creature) {}

    void OnLoad() override
    {
        _setMeleeDisabled(true);
        m_replaceTimer.start(5000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_replaceTimer.hasElapsed() || _isInCombat() || getDungeon() == nullptr)
            return;

        // the emperor's hall is only reached after Magmus, until then the group may still change
        m_replaceTimer.start(5000);

        bool hasPlayer = false;
        for (const auto& [guid, player] : getDungeon()->getPlayers())
        {
            if (player == nullptr || player->isGMFlagSet())
                continue;

            hasPlayer = true;
            if (!player->hasQuestFinished(player->isTeamHorde() ? QUEST_ROYAL_RESCUE_HORDE : QUEST_FATE_OF_THE_KINGDOM))
                return;
        }

        if (!hasPlayer)
            return;

        m_replaceTimer.stop();
        getDungeon()->spawnCreatureAt(CN_HIGH_PRIESTESS, getCreature()->GetPosition());
        despawn(0, 0);
    }

private:
    EventTimer m_replaceTimer;
};

void SetupBlackrockDepths(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_BLACKROCK_DEPTHS, &BlackrockDepthsInstanceScript::Create);

    mgr->register_creature_script(CN_GRIMSTONE, &HighJusticeGrimstoneAI::Create);
    mgr->register_dummy_spell(SPELL_SUMMON_THELDREN, &SummonTheldren);

    mgr->register_creature_gossip(CN_DOOMREL, new DoomrelGossip());
    mgr->register_creature_gossip(CN_GLOOMREL, new GloomrelGossip());

    mgr->register_creature_script(CN_IRONHAND_GUARDIAN, &IronhandGuardianAI::Create);

    mgr->register_creature_script(CN_PHALANX, &PhalanxAI::Create);
    mgr->register_creature_script(CN_PRIVATE_ROCKNOT, &PrivateRocknotAI::Create);
    mgr->register_creature_script(CN_MISTRESS_NAGMARA, &MistressNagmaraAI::Create);
    mgr->register_creature_gossip(CN_MISTRESS_NAGMARA, new MistressNagmaraGossip());
    mgr->register_creature_script(CN_PLUGGER_SPAZZRING, &PluggerSpazzringAI::Create);
    mgr->register_creature_script(CN_GRIM_PATRON, &BarPatronAI::Create);
    mgr->register_creature_script(CN_GUZZLING_PATRON, &BarPatronAI::Create);
    mgr->register_creature_script(CN_HAMMERED_PATRON, &BarPatronAI::Create);
    mgr->register_creature_script(CN_HURLEY_BLACKBREATH, &HurleyBlackbreathAI::Create);

    mgr->register_creature_script(CN_MARSHAL_WINDSOR, &MarshalWindsorAI::Create);
    mgr->register_creature_script(CN_DUGHAL_STORMWING, &JailPrisonerAI::Create);
    mgr->register_creature_script(CN_TOBIAS_SEECHER, &JailPrisonerAI::Create);
    mgr->register_creature_gossip(CN_DUGHAL_STORMWING, new JailPrisonerGossip());
    mgr->register_creature_gossip(CN_TOBIAS_SEECHER, new JailPrisonerGossip());

    mgr->register_creature_script(CN_AMBASSADOR_FLAMELASH, &AmbassadorFlamelashAI::Create);
    mgr->register_creature_script(CN_GENERAL_ANGERFORGE, &GeneralAngerforgeAI::Create);
    mgr->register_creature_script(CN_EMPEROR_THAURISSAN, &EmperorThaurissanAI::Create);
    mgr->register_creature_script(CN_PRINCESS_MOIRA, &PrincessMoiraAI::Create);
}
