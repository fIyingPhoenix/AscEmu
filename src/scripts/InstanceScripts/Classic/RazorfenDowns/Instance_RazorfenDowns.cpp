/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "Instance_RazorfenDowns.h"

#include "Management/QuestProperties.hpp"
#include "Movement/MovementManager.h"
#include "Objects/GameObject.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/EscortAIScript.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Utilities/Random.hpp"

#include <array>
#include <cmath>
#include <list>
#include <numbers>
#include <set>
#include <sstream>

using namespace RazorfenDowns;

namespace
{
    //////////////////////////////////////////////////////////////////////////////////////////
    // Gong of Tuten'kash

    struct GongWave
    {
        uint32_t creatureEntry;
        uint8_t count;
    };

    constexpr std::array<GongWave, 3> GongWaves =
    {{
        { CN_TOMB_FIEND, 8 },
        { CN_TOMB_REAVER, 4 },
        { CN_TUTENKASH, 1 }
    }};

    // the two corridors the waves come from
    const std::array<LocationVector, 2> GongCorridors =
    {{
        { 2484.83f, 811.11f, 43.40f, 1.67f },
        { 2546.03f, 902.77f, 47.16f, 5.04f }
    }};

    constexpr float GongWaveSpread = 5.0f;

    //////////////////////////////////////////////////////////////////////////////////////////
    // Ritual of Belnistrasz

    constexpr uint32_t BelnistraszPathId = 851600;
    constexpr uint32_t BelnistraszRitualPoint = 24;
    constexpr uint32_t BelnistraszEscortFaction = 250;

    enum class RitualAction : uint8_t
    {
        Say,
        Wave,
        Plaguemaw,
        Finish
    };

    struct RitualStep
    {
        uint32_t timeMs;
        RitualAction action;
        uint32_t textId;
    };

    // ordered by the time since the start of the ritual
    constexpr std::array<RitualStep, 13> RitualSteps =
    {{
        { 0,      RitualAction::Wave, 0 },
        { 36000,  RitualAction::Wave, 0 },
        { 60000,  RitualAction::Say, SAY_BELNISTRASZ_3_MINUTES },
        { 72000,  RitualAction::Wave, 0 },
        { 108000, RitualAction::Wave, 0 },
        { 122000, RitualAction::Say, SAY_BELNISTRASZ_2_MINUTES },
        { 144000, RitualAction::Wave, 0 },
        { 180000, RitualAction::Wave, 0 },
        { 184000, RitualAction::Say, SAY_BELNISTRASZ_1_MINUTE },
        { 216000, RitualAction::Wave, 0 },
        { 227000, RitualAction::Plaguemaw, 0 },
        { 245000, RitualAction::Say, SAY_BELNISTRASZ_DONE },
        { 248000, RitualAction::Finish, 0 }
    }};

    const std::array<LocationVector, 3> RitualWavePositions =
    {{
        { 2582.79f, 954.392f, 52.4821f, 3.78736f },
        { 2569.42f, 956.380f, 52.2732f, 5.42797f },
        { 2570.62f, 942.393f, 53.7433f, 0.71558f }
    }};

    const LocationVector BrazierPosition = { 2577.2f, 947.078f, 53.1676f, 2.35619f };
}

class RazorfenDownsInstanceScript : public InstanceScript
{
public:
    explicit RazorfenDownsInstanceScript(WorldMap* pMapMgr) : InstanceScript(pMapMgr) {}
    static InstanceScript* Create(WorldMap* pMapMgr) { return new RazorfenDownsInstanceScript(pMapMgr); }

    void OnGameObjectActivate(GameObject* gameObject, Player* /*player*/) override
    {
        if (gameObject->getEntry() != GO_GONG || !m_waveGuids.empty() || m_wavesDone >= GongWaves.size())
            return;

        callWave(gameObject, GongWaves[m_wavesDone]);

        // silent until the wave is dead
        if (!m_waveGuids.empty())
            gameObject->addFlags(GO_FLAG_NONSELECTABLE);
    }

    void OnGameObjectPushToWorld(GameObject* gameObject) override
    {
        if (gameObject->getEntry() == GO_GONG && m_wavesDone >= GongWaves.size())
            gameObject->addFlags(GO_FLAG_NONSELECTABLE);
    }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr || m_waveGuids.erase(victim->getGuid()) == 0 || !m_waveGuids.empty())
            return;

        ++m_wavesDone;
        saveToDB();

        if (m_wavesDone < GongWaves.size())
        {
            for (GameObject* gong : getGameObjectsSetForEntry(GO_GONG))
                gong->removeFlags(GO_FLAG_NONSELECTABLE);
        }
    }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t wavesDone = 0;
        if (data >> wavesDone)
            m_wavesDone = wavesDone;

        if (m_wavesDone >= GongWaves.size())
        {
            for (GameObject* gong : getGameObjectsSetForEntry(GO_GONG))
                gong->addFlags(GO_FLAG_NONSELECTABLE);
        }
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        data << m_wavesDone << ' ';
    }

private:
    void callWave(GameObject* gong, GongWave const& wave)
    {
        for (uint8_t i = 0; i < wave.count; ++i)
        {
            LocationVector const& corridor = GongCorridors[i % GongCorridors.size()];

            // spread over a circle, a single creature stands in the middle
            const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(wave.count);
            const float spread = wave.count > 1 ? GongWaveSpread : 0.0f;

            Creature* creature = spawnCreature(wave.creatureEntry, corridor.x + spread * std::cos(angle),
                corridor.y + spread * std::sin(angle), corridor.z, corridor.o);
            if (creature == nullptr)
                continue;

            m_waveGuids.insert(creature->getGuid());
            creature->setMoveWalk(false);
            creature->getMovementManager()->movePoint(1, gong->GetPosition());
        }
    }

    uint32_t m_wavesDone = 0;
    std::set<uint64_t> m_waveGuids;
};

// Quest "Extinguishing the Idol"
class BelnistraszAI : public EscortAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new BelnistraszAI(creature); }
    explicit BelnistraszAI(Creature* creature) : EscortAIScript(creature)
    {
        addAISpell(SPELL_FIREBALL, 60.0f, TARGET_ATTACKING, 0, 3);
        addAISpell(SPELL_FROST_NOVA, 25.0f, TARGET_SELF, 0, 12);
    }

    void onQuestAccept(Player* player, QuestProperties const* quest) override
    {
        if (quest->id == QUEST_EXTINGUISHING_THE_IDOL && startEscort(player, quest->id, BelnistraszPathId, BelnistraszEscortFaction))
            sendDBChatMessage(SAY_BELNISTRASZ_START, player);
    }

    void OnCombatStart(Unit* target) override
    {
        if (isEscortActive() && !m_ritualRunning)
            sendDBChatMessage(Util::getRandomUInt(SAY_BELNISTRASZ_COMBAT_FIRST, SAY_BELNISTRASZ_COMBAT_LAST), target);
    }

    // the ritual is not interrupted to fight back
    bool canAttackTarget(Unit* /*target*/) override { return !m_ritualRunning; }
    bool onAttackStart(Unit* /*target*/) override { return m_ritualRunning; }

    void onEscortPoint(uint32_t pointId) override
    {
        if (pointId != BelnistraszRitualPoint || m_ritualRunning)
            return;

        m_ritualRunning = true;
        m_ritualTimeMs = 0;
        m_nextStep = 0;

        setReactState(REACT_PASSIVE);
        sendDBChatMessage(SAY_BELNISTRASZ_RITUAL);
        getCreature()->castSpell(getCreature(), SPELL_IDOL_SHUTDOWN, false);
    }

    void AIUpdate(unsigned long timePassed) override
    {
        if (!m_ritualRunning)
            return;

        m_ritualTimeMs += static_cast<uint32_t>(timePassed);

        while (m_ritualRunning && m_nextStep < RitualSteps.size() && RitualSteps[m_nextStep].timeMs <= m_ritualTimeMs)
            runRitualStep(RitualSteps[m_nextStep++]);
    }

    void OnDied(Unit* killer) override
    {
        m_ritualRunning = false;
        EscortAIScript::OnDied(killer);
    }

    void OnDespawn() override
    {
        m_ritualRunning = false;
        EscortAIScript::OnDespawn();
    }

private:
    void runRitualStep(RitualStep const& step)
    {
        switch (step.action)
        {
            case RitualAction::Say:
                sendDBChatMessage(step.textId);
                break;
            case RitualAction::Wave:
                callIdolRoom(SPELL_IDOL_ROOM_WAVE);
                break;
            case RitualAction::Plaguemaw:
                callIdolRoom(SPELL_IDOL_ROOM_PLAGUEMAW);
                break;
            case RitualAction::Finish:
                finishRitual();
                break;
        }
    }

    void callIdolRoom(uint32_t spellId)
    {
        const auto& position = RitualWavePositions[Util::getRandomUInt(0, static_cast<uint32_t>(RitualWavePositions.size() - 1))];
        if (Creature* spawner = summonCreature(CN_IDOL_ROOM_SPAWNER, position, TIMED_DESPAWN, 10000))
            spawner->castSpell(spawner, spellId, true);
    }

    void finishRitual()
    {
        m_ritualRunning = false;

        finishEscort();
        getCreature()->castSpell(getCreature(), SPELL_IDOL_ROOM_SHAKE, true);

        for (const uint32_t fireEntry : { GO_IDOL_OVEN_FIRE, GO_IDOL_CUP_FIRE, GO_IDOL_MOUTH_FIRE })
        {
            std::list<GameObject*> fires;
            GetGameObjectListWithEntryInGrid(fires, fireEntry, 40.0f);
            for (GameObject* fire : fires)
                fire->despawn(0, 0);
        }

        // the brazier he leaves behind gives the reward
        if (getInstanceScript() != nullptr && findNearestGameObject(GO_BELNISTRASZ_BRAZIER, 20.0f) == nullptr)
            getInstanceScript()->spawnGameObject(GO_BELNISTRASZ_BRAZIER, BrazierPosition.x, BrazierPosition.y, BrazierPosition.z, BrazierPosition.o, 1);

        despawn(3000, 0);
    }

    bool m_ritualRunning = false;
    uint32_t m_ritualTimeMs = 0;
    size_t m_nextStep = 0;
};

void SetupRazorfenDowns(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_RAZORFEN_DOWNS, &RazorfenDownsInstanceScript::Create);
    mgr->register_creature_script(CN_BELNISTRASZ, &BelnistraszAI::Create);
}
