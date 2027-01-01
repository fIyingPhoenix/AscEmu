/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "DungeonEventScript.h"
#include "Instance_Maraudon.h"

#include "Movement/MovementManager.h"
#include "Movement/WaypointManager.h"
#include "Server/Script/CreatureAIScript.hpp"
#include "Server/Script/ScriptMgr.hpp"

#include <sstream>

using namespace Maraudon;

namespace
{
    constexpr uint32_t LarvaPath = 1353300;
    constexpr uint32_t LarvaPathEnd = 29;
    constexpr uint32_t LarvaIntervalMs = 60000;
    const LocationVector LarvaPosition = { 937.213f, -377.967f, -50.3455f, 2.578f };
}

class MaraudonInstanceScript : public DungeonEventScript
{
public:
    explicit MaraudonInstanceScript(WorldMap* pMapMgr) : DungeonEventScript(pMapMgr) { m_larvaTimer.start(LarvaIntervalMs); }
    static InstanceScript* Create(WorldMap* pMapMgr) { return new MaraudonInstanceScript(pMapMgr); }

    void onUpdate() override
    {
        if (m_isNoxxionDead || m_isLarvaSpewerBroken || !m_larvaTimer.hasElapsed())
            return;

        m_larvaTimer.start(LarvaIntervalMs);

        // nobody there to see it
        if (findLivingPlayer(LarvaPosition, 250.0f) == nullptr)
            return;

        Creature* larva = spawnCreatureAt(CN_SPEWED_LARVA, LarvaPosition);
        if (larva == nullptr)
            return;

        if (WaypointPath* path = sWaypointMgr->getCustomScriptWaypointPath(LarvaPath))
            larva->getMovementManager()->movePath(*path, false);
    }

    void OnGameObjectActivate(GameObject* gameObject, Player* /*player*/) override
    {
        if (gameObject->getEntry() == GO_LARVA_SPEWER)
            breakLarvaSpewer();
    }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr || victim->getEntry() != CN_NOXXION)
            return;

        m_isNoxxionDead = true;
        openDoor(GO_CORRUPTION_SPEWER);
        breakLarvaSpewer();
        saveToDB();
    }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t isNoxxionDead = 0;
        if (!(data >> isNoxxionDead) || isNoxxionDead == 0)
            return;

        m_isNoxxionDead = true;
        openDoor(GO_CORRUPTION_SPEWER);
        breakLarvaSpewer();
    }

    void writeSaveDataExtended(std::ostringstream& data) override { data << uint32_t(m_isNoxxionDead) << ' '; }

private:
    void breakLarvaSpewer()
    {
        m_isLarvaSpewerBroken = true;
        setObjectState(GO_LARVA_SPEWER, GO_STATE_OPEN);
        setObjectUsable(GO_LARVA_SPEWER, false);
    }

    bool m_isNoxxionDead = false;
    bool m_isLarvaSpewerBroken = false;
    EventTimer m_larvaTimer;
};

// Crawls from the spewer to the water of Noxxion
class SpewedLarvaAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new SpewedLarvaAI(creature); }
    explicit SpewedLarvaAI(Creature* creature) : CreatureAIScript(creature) {}

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId == LarvaPath && nodeId == LarvaPathEnd)
            despawn(30000, 0);
    }
};

// Toxic Volley and Spore Cloud come from creature_ai_scripts
class NoxxionAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new NoxxionAI(creature); }
    explicit NoxxionAI(Creature* creature) : CreatureAIScript(creature) {}

    void InitOrReset() override
    {
        gatherAgain();
        getCreature()->removeAllAurasById(SPELL_DISSOLVED);
    }

    void OnCombatStart(Unit* /*target*/) override
    {
        m_uppercutTimer.start(16000);
        m_dissolveTimer.start(19000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!isAlive() || !_isInCombat())
            return;

        if (m_isDissolved)
        {
            if (!getCreature()->hasAurasWithId(SPELL_DISSOLVED))
                gatherAgain();

            return;
        }

        if (_isCasting())
            return;

        if (m_dissolveTimer.hasElapsed())
        {
            m_dissolveTimer.start(40000);
            dissolve();
        }
        else if (m_uppercutTimer.hasElapsed())
        {
            m_uppercutTimer.start(12000);
            if (Unit* target = getCreature()->getAIInterface()->getCurrentTarget())
                getCreature()->castSpell(target, SPELL_UPPERCUT, false);
        }
    }

private:
    // falls apart into five spawns and cannot be hit until the aura is over
    void dissolve()
    {
        m_isDissolved = true;
        getCreature()->castSpell(getCreature(), SPELL_DISSOLVED, true);
        getCreature()->castSpell(getCreature(), SPELL_SUMMON_SPAWNS, true);
        // not "not selectable", a creature with that flag cannot attack either and leaves the fight
        getCreature()->addUnitFlags(UNIT_FLAG_NON_ATTACKABLE);
        _setMeleeDisabled(true);
        setRooted(true);
    }

    void gatherAgain()
    {
        if (!m_isDissolved)
            return;

        m_isDissolved = false;
        getCreature()->removeUnitFlags(UNIT_FLAG_NON_ATTACKABLE);
        _setMeleeDisabled(false);
        setRooted(false);
    }

    bool m_isDissolved = false;
    EventTimer m_uppercutTimer;
    EventTimer m_dissolveTimer;
};

void SetupMaraudon(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_MARAUDON, &MaraudonInstanceScript::Create);

    mgr->register_creature_script(CN_NOXXION, &NoxxionAI::Create);
    mgr->register_creature_script(CN_SPEWED_LARVA, &SpewedLarvaAI::Create);
}
