/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "Instance_Uldaman.h"

#include "Map/Maps/WorldMap.hpp"
#include "Objects/GameObject.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/CreatureAIScript.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellInfo.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <initializer_list>
#include <sstream>

using namespace Uldaman;

namespace
{
    constexpr uint32_t KeeperPauseMs = 5000;
    constexpr uint32_t StatueFlags = UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_PACIFIED;
}

// A figure of stone that does nothing until it is woken. It turns back to stone when its fight is over.
class UldamanStatueAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new UldamanStatueAI(creature); }
    explicit UldamanStatueAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnLoad() override { InitOrReset(); }
    void InitOrReset() override { turnToStone(); }

    // the stone stands still whoever comes near
    bool canAttackTarget(Unit* /*target*/) override { return m_awake; }

    bool isAwake() const { return m_awake; }

    void awaken(Unit* target)
    {
        if (m_awake || !isAlive())
            return;

        m_awake = true;
        getCreature()->getAIInterface()->setAllowedToEnterCombat(true);
        getCreature()->removeAllAurasById(m_stoneSpell);
        getCreature()->removeUnitFlags(StatueFlags);
        setReactState(REACT_AGGRESSIVE);

        if (target != nullptr)
            attackStart(target);
    }

protected:
    void turnToStone()
    {
        m_awake = false;
        setReactState(REACT_PASSIVE);
        // or the fight of a neighbour pulls the stone along, and it turns to stone again once it is awake
        getCreature()->getAIInterface()->setAllowedToEnterCombat(false);
        getCreature()->addUnitFlags(StatueFlags);

        if (!getCreature()->hasAurasWithId(m_stoneSpell))
            getCreature()->castSpell(getCreature(), m_stoneSpell, true);
    }

    uint32_t m_stoneSpell = SPELL_STONED;

private:
    bool m_awake = false;
};

class UldamanInstanceScript : public InstanceScript
{
public:
    explicit UldamanInstanceScript(WorldMap* pMapMgr) : InstanceScript(pMapMgr) { }
    static InstanceScript* Create(WorldMap* pMapMgr) { return new UldamanInstanceScript(pMapMgr); }

    void OnGameObjectPushToWorld(GameObject* gameObject) override
    {
        switch (gameObject->getEntry())
        {
            case GO_TEMPLE_DOOR_UPPER:
            case GO_TEMPLE_DOOR_LOWER:
                if (m_keepersDone)
                    gameObject->setState(GO_STATE_OPEN);
                break;
            case GO_ANCIENT_VAULT:
                if (m_archaedasDone)
                    gameObject->setState(GO_STATE_OPEN);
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
            case CN_STONE_KEEPER:
                onKeeperDied(victim);
                break;
            case CN_ARCHAEDAS:
                m_archaedasDone = true;
                openDoors();
                saveToDB();
                break;
            default:
                break;
        }
    }

    void UpdateEvent() override
    {
        if (!m_keepersRunning || m_nextKeeperTime == 0 || static_cast<int32_t>(Util::getMSTime() - m_nextKeeperTime) < 0)
            return;

        m_nextKeeperTime = 0;
        wakeNextKeeper();
    }

    void startKeepers(Player* player)
    {
        if (m_keepersDone || m_keepersRunning || player == nullptr)
            return;

        m_keepersRunning = true;
        m_starterGuid = player->getGuid();
        scheduleNextKeeper();
    }

    // one keeper lost its fight target: all of them have to be fought again
    void resetKeepers()
    {
        if (!m_keepersRunning)
            return;

        m_keepersRunning = false;
        m_nextKeeperTime = 0;
        respawnDead({ CN_STONE_KEEPER });
    }

    void startArchaedas(Player* player);

    void resetArchaedasRoom()
    {
        respawnDead({ CN_EARTHEN_GUARDIAN, CN_EARTHEN_HALLSHAPER, CN_EARTHEN_CUSTODIAN, CN_VAULT_WARDER });
    }

    Player* getEventStarter() { return mInstance->getPlayer(WoWGuid(m_starterGuid)); }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t keepersDone = 0;
        uint32_t archaedasDone = 0;
        if (data >> keepersDone >> archaedasDone)
        {
            m_keepersDone = keepersDone != 0;
            m_archaedasDone = archaedasDone != 0;
        }

        openDoors();
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        data << uint32_t(m_keepersDone) << ' ' << uint32_t(m_archaedasDone) << ' ';
    }

private:
    void openDoors()
    {
        if (m_keepersDone)
        {
            setGameObjectStateForEntry(GO_TEMPLE_DOOR_UPPER, GO_STATE_OPEN);
            setGameObjectStateForEntry(GO_TEMPLE_DOOR_LOWER, GO_STATE_OPEN);
        }

        if (m_archaedasDone)
            setGameObjectStateForEntry(GO_ANCIENT_VAULT, GO_STATE_OPEN);
    }

    void scheduleNextKeeper() { m_nextKeeperTime = std::max<uint32_t>(Util::getMSTime() + KeeperPauseMs, 1); }

    void onKeeperDied(Creature const* victim)
    {
        if (m_keepersDone)
            return;

        for (const Creature* keeper : getCreatureSetForEntry(CN_STONE_KEEPER))
        {
            if (keeper != victim && keeper->isAlive())
            {
                scheduleNextKeeper();
                return;
            }
        }

        m_keepersRunning = false;
        m_keepersDone = true;
        openDoors();
        saveToDB();
    }

    void wakeNextKeeper()
    {
        for (Creature* keeper : getCreatureSetForEntry(CN_STONE_KEEPER))
        {
            auto* statue = dynamic_cast<UldamanStatueAI*>(keeper->GetScript());
            if (statue == nullptr || !keeper->isAlive() || statue->isAwake())
                continue;

            Player* target = getEventStarter();
            if (target == nullptr || !target->isAlive() || !keeper->isInRange(target, 100.0f))
                target = statue->getNearestPlayer();

            if (target == nullptr || !target->isAlive())
                resetKeepers();
            else
                statue->awaken(target);

            return;
        }
    }

    void respawnDead(std::initializer_list<uint32_t> entries)
    {
        for (const uint32_t entry : entries)
            for (Creature* creature : getCreatureSetForEntry(entry))
                if (!creature->isAlive())
                    creature->despawn(0, 1000);
    }

    bool m_keepersDone = false;
    bool m_archaedasDone = false;
    bool m_keepersRunning = false;
    uint32_t m_nextKeeperTime = 0;
    uint64_t m_starterGuid = 0;
};

class StoneKeeperAI : public UldamanStatueAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new StoneKeeperAI(creature); }
    explicit StoneKeeperAI(Creature* creature) : UldamanStatueAI(creature) {}

    void OnCombatStop(Unit* /*target*/) override
    {
        if (!isAlive())
            return;

        if (auto* instance = dynamic_cast<UldamanInstanceScript*>(getInstanceScript()))
            instance->resetKeepers();
    }
};

class ArchaedasAI : public UldamanStatueAI
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new ArchaedasAI(creature); }
    explicit ArchaedasAI(Creature* creature) : UldamanStatueAI(creature) { m_stoneSpell = SPELL_FREEZE_ANIM; }

    void InitOrReset() override
    {
        turnToStone();

        m_introTimeMs = 0;
        m_introStep = IntroStep::None;
        m_guardiansCalled = false;
        m_wardersCalled = false;
        m_nextDwarfMs = 10000;
        m_nextTremorMs = Util::getRandomUInt(7000, 14000);
    }

    void startIntro()
    {
        if (m_introStep != IntroStep::None || isAwake() || !isAlive())
            return;

        m_introStep = IntroStep::BreakFree;
        m_introTimeMs = 0;
        getCreature()->castSpell(getCreature(), SPELL_ARCHAEDAS_AWAKENS, true);
    }

    void OnCombatStop(Unit* /*target*/) override
    {
        if (!isAlive())
            return;

        if (auto* instance = dynamic_cast<UldamanInstanceScript*>(getInstanceScript()))
            instance->resetArchaedasRoom();
    }

    void OnTargetDied(Unit* target) override
    {
        if (target != nullptr && target->isPlayer())
            sendDBChatMessage(SAY_ARCHAEDAS_KILL);
    }

    void AIUpdate(unsigned long timePassed) override
    {
        const auto passedMs = static_cast<uint32_t>(timePassed);

        if (m_introStep != IntroStep::None)
            updateIntro(passedMs);
        else if (isAwake() && _isInCombat())
            updateFight(passedMs);
    }

private:
    enum class IntroStep : uint8_t
    {
        None,
        BreakFree,
        Attack
    };

    void updateIntro(uint32_t passedMs)
    {
        m_introTimeMs += passedMs;

        if (m_introStep == IntroStep::BreakFree && m_introTimeMs >= 2000)
        {
            sendDBChatMessage(EMOTE_ARCHAEDAS_BREAKS_FREE);
            m_introStep = IntroStep::Attack;
        }
        else if (m_introStep == IntroStep::Attack && m_introTimeMs >= 5000)
        {
            m_introStep = IntroStep::None;

            auto* instance = dynamic_cast<UldamanInstanceScript*>(getInstanceScript());
            Player* target = instance != nullptr ? instance->getEventStarter() : nullptr;
            if (target == nullptr || !target->isAlive())
                target = getNearestPlayer();

            // nobody is left in the room, he stays stone
            if (target == nullptr || !target->isAlive())
                return;

            sendDBChatMessage(SAY_ARCHAEDAS_AGGRO);
            awaken(target);
        }
    }

    void updateFight(uint32_t passedMs)
    {
        const int32_t healthPercent = _getHealthPercent();

        if (!m_guardiansCalled && healthPercent <= 66)
        {
            m_guardiansCalled = true;
            sendDBChatMessage(SAY_ARCHAEDAS_GUARDIANS);
            getCreature()->castSpell(getCreature(), SPELL_AWAKEN_GUARDIANS, true);
            wakeAll(CN_EARTHEN_GUARDIAN);
        }

        if (!m_wardersCalled && healthPercent <= 33)
        {
            m_wardersCalled = true;
            sendDBChatMessage(SAY_ARCHAEDAS_WARDERS);
            wakeAll(CN_VAULT_WARDER);
        }

        // single dwarfs join him until he calls the warders
        if (!m_wardersCalled && countDown(m_nextDwarfMs, passedMs))
        {
            wakeNearestDwarf();
            m_nextDwarfMs = Util::getRandomUInt(9000, 12000);
        }

        if (countDown(m_nextTremorMs, passedMs))
        {
            getCreature()->castSpell(getCreature(), SPELL_GROUND_TREMOR, false);
            m_nextTremorMs = Util::getRandomUInt(8000, 17000);
        }
    }

    static bool countDown(uint32_t& timeMs, uint32_t passedMs)
    {
        timeMs = timeMs > passedMs ? timeMs - passedMs : 0;
        return timeMs == 0;
    }

    Unit* getFightTarget() { return getCreature()->getAIInterface()->getCurrentTarget(); }

    void wakeAll(uint32_t entry)
    {
        for (Creature* creature : getInstanceScript()->getCreatureSetForEntry(entry))
            if (auto* statue = dynamic_cast<UldamanStatueAI*>(creature->GetScript()))
                statue->awaken(getFightTarget());
    }

    void wakeNearestDwarf()
    {
        UldamanStatueAI* nearestStatue = nullptr;
        float nearestDistance = 0.0f;

        for (const uint32_t entry : { CN_EARTHEN_HALLSHAPER, CN_EARTHEN_CUSTODIAN })
        {
            for (Creature* creature : getInstanceScript()->getCreatureSetForEntry(entry))
            {
                auto* statue = dynamic_cast<UldamanStatueAI*>(creature->GetScript());
                if (statue == nullptr || statue->isAwake() || !creature->isAlive())
                    continue;

                const float distance = getCreature()->getDistance(creature);
                if (nearestStatue != nullptr && distance >= nearestDistance)
                    continue;

                nearestStatue = statue;
                nearestDistance = distance;
            }
        }

        if (nearestStatue == nullptr)
            return;

        getCreature()->castSpell(nearestStatue->getCreature(), SPELL_AWAKEN_DWARF, true);
        nearestStatue->awaken(getFightTarget());
    }

    IntroStep m_introStep = IntroStep::None;
    uint32_t m_introTimeMs = 0;
    bool m_guardiansCalled = false;
    bool m_wardersCalled = false;
    uint32_t m_nextDwarfMs = 0;
    uint32_t m_nextTremorMs = 0;
};

void UldamanInstanceScript::startArchaedas(Player* player)
{
    if (m_archaedasDone || player == nullptr)
        return;

    m_starterGuid = player->getGuid();

    for (Creature* creature : getCreatureSetForEntry(CN_ARCHAEDAS))
        if (auto* archaedas = dynamic_cast<ArchaedasAI*>(creature->GetScript()))
            archaedas->startIntro();
}

// both altars only send an event, the third player at the altar casts it
bool UldamanAltar(uint8_t /*effectIndex*/, Spell* spell)
{
    Player* player = spell->getPlayerCaster();
    if (player == nullptr || player->getWorldMap() == nullptr)
        return true;

    auto* instance = dynamic_cast<UldamanInstanceScript*>(player->getWorldMap()->getScript());
    if (instance == nullptr)
        return true;

    if (spell->getSpellInfo()->getId() == SPELL_ALTAR_OF_THE_KEEPERS)
        instance->startKeepers(player);
    else
        instance->startArchaedas(player);

    return true;
}

void SetupUldaman(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_ULDAMAN, &UldamanInstanceScript::Create);

    mgr->register_creature_script(CN_STONE_KEEPER, &StoneKeeperAI::Create);
    mgr->register_creature_script(CN_ARCHAEDAS, &ArchaedasAI::Create);

    for (const uint32_t entry : { CN_EARTHEN_GUARDIAN, CN_EARTHEN_HALLSHAPER, CN_EARTHEN_CUSTODIAN, CN_VAULT_WARDER })
        mgr->register_creature_script(entry, &UldamanStatueAI::Create);

    mgr->register_script_effect(SPELL_ALTAR_OF_THE_KEEPERS, &UldamanAltar);
    mgr->register_script_effect(SPELL_ALTAR_OF_ARCHAEDAS, &UldamanAltar);
}
