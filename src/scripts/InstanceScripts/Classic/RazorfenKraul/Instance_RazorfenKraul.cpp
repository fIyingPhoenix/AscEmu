/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "Instance_RazorfenKraul.h"

#include "Management/QuestProperties.hpp"
#include "Movement/MovementManager.h"
#include "Objects/GameObject.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/EscortAIScript.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Spell/Spell.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <sstream>
#include <vector>

using namespace RazorfenKraul;

namespace
{
    constexpr uint32_t TuberVisibleTimeMs = 5 * 60 * 1000;
    constexpr float TuberSearchRange = 40.0f;

    constexpr uint32_t WillixPathId = 450800;
    constexpr uint32_t WillixEscortFaction = 113;
}

class RazorfenKraulInstanceScript : public InstanceScript
{
public:
    explicit RazorfenKraulInstanceScript(WorldMap* pMapMgr) : InstanceScript(pMapMgr) {}
    static InstanceScript* Create(WorldMap* pMapMgr) { return new RazorfenKraulInstanceScript(pMapMgr); }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr || victim->getEntry() != CN_DEATHS_HEAD_WARD_KEEPER || m_wardOpen)
            return;

        for (const Creature* keeper : getCreatureSetForEntry(CN_DEATHS_HEAD_WARD_KEEPER))
            if (keeper != victim && keeper->isAlive())
                return;

        m_wardOpen = true;
        setGameObjectStateForEntry(GO_AGATHELOS_WARD, GO_STATE_OPEN);
        saveToDB();
    }

    void OnGameObjectPushToWorld(GameObject* gameObject) override
    {
        switch (gameObject->getEntry())
        {
            case GO_AGATHELOS_WARD:
                if (m_wardOpen)
                    gameObject->setState(GO_STATE_OPEN);
                break;
            case GO_BLUELEAF_TUBER:
                // the object is still on its way into the world, it is buried with the next update
                m_tubersToBury.push_back({ gameObject->getGuid(), 0 });
                break;
            default:
                break;
        }
    }

    void UpdateEvent() override
    {
        const uint32_t now = Util::getMSTime();

        std::erase_if(m_tubersToBury, [this, now](BuryEntry const& entry)
        {
            if (entry.visibleSince != 0 && now - entry.visibleSince < TuberVisibleTimeMs)
                return false;

            if (GameObject* tuber = getGameObjectByGuid(WoWGuid(entry.guid)))
                setTuberBuried(tuber, true);

            return true;
        });
    }

    GameObject* findBuriedTuber(Unit* searcher)
    {
        GameObject* nearestTuber = nullptr;
        float nearestDistance = TuberSearchRange;

        for (GameObject* tuber : getGameObjectsSetForEntry(GO_BLUELEAF_TUBER))
        {
            if (!isGameObjectHidden(tuber))
                continue;

            const float distance = searcher->getDistance(tuber);
            if (distance > nearestDistance || !searcher->IsWithinLOSInMap(tuber))
                continue;

            nearestTuber = tuber;
            nearestDistance = distance;
        }

        return nearestTuber;
    }

    void digOutTuber(uint64_t guid)
    {
        GameObject* tuber = getGameObjectByGuid(WoWGuid(guid));
        if (tuber == nullptr || !isGameObjectHidden(tuber))
            return;

        setTuberBuried(tuber, false);
        m_tubersToBury.push_back({ guid, std::max<uint32_t>(Util::getMSTime(), 1) });
    }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t wardOpen = 0;
        if (data >> wardOpen)
            m_wardOpen = wardOpen != 0;

        if (m_wardOpen)
            setGameObjectStateForEntry(GO_AGATHELOS_WARD, GO_STATE_OPEN);
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        data << uint32_t(m_wardOpen) << ' ';
    }

private:
    struct BuryEntry
    {
        uint64_t guid;
        uint32_t visibleSince;      // 0 = not dug out yet, bury at once
    };

    void setTuberBuried(GameObject* tuber, bool buried)
    {
        setGameObjectHidden(tuber, buried);

        if (buried)
            tuber->addFlags(GO_FLAG_UNTARGETABLE);
        else
            tuber->removeFlags(GO_FLAG_UNTARGETABLE);
    }

    bool m_wardOpen = false;
    std::vector<BuryEntry> m_tubersToBury;
};

// Quest "Willix the Importer"
class WillixTheImporterAI : public EscortAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new WillixTheImporterAI(creature); }
    explicit WillixTheImporterAI(Creature* creature) : EscortAIScript(creature) {}

    void onQuestAccept(Player* player, QuestProperties const* quest) override
    {
        if (quest->id == QUEST_WILLIX_THE_IMPORTER && startEscort(player, quest->id, WillixPathId, WillixEscortFaction))
            sendDBChatMessage(SAY_WILLIX_START, player);
    }

    void OnCombatStart(Unit* target) override
    {
        // he does not comment on every fight
        if (isEscortActive() && Util::checkChance(60.0f))
            sendDBChatMessage(Util::getRandomUInt(SAY_WILLIX_COMBAT_FIRST, SAY_WILLIX_COMBAT_LAST), target);
    }

    void onEscortPoint(uint32_t pointId) override
    {
        switch (pointId)
        {
            case 3:
                sendDBChatMessage(SAY_WILLIX_CHARLGA);
                break;
            case 7:
                sendDBChatMessage(SAY_WILLIX_TRENCH);
                break;
            case 10:
                sendDBChatMessage(SAY_WILLIX_CORNER);
                break;
            case 15:
                sendDBChatMessage(SAY_WILLIX_SMELL);
                ambush({ 2151.42f, 1733.18f, 52.10f });
                ambush({ 2144.46f, 1726.89f, 51.93f });
                break;
            case 26:
                sendDBChatMessage(SAY_WILLIX_WAY_OUT);
                break;
            case 34:
                sendDBChatMessage(SAY_WILLIX_ABOVE_TRENCH);
                break;
            case 45:
                sendDBChatMessage(SAY_WILLIX_ALMOST_OUT);
                ambush({ 1956.43f, 1597.97f, 81.75f });
                ambush({ 1958.97f, 1599.01f, 81.44f });
                break;
            case 46:
                sendDBChatMessage(SAY_WILLIX_THANKS);
                finishEscort();
                // the reward is his to give, he stays a minute for it
                getCreature()->addNpcFlags(UNIT_NPC_FLAG_QUESTGIVER);
                despawn(60000, 1000);
                break;
            default:
                break;
        }
    }

private:
    void ambush(LocationVector const& position)
    {
        if (Creature* agamar = summonCreature(CN_RAGING_AGAMAR, position, TIMED_DESPAWN_OUT_OF_COMBAT, 25000))
            agamar->getAIInterface()->attackStartIfCan(getCreature());
    }
};

// Quest "Blueleaf Tubers"
class SnufflenoseGopherAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new SnufflenoseGopherAI(creature); }
    explicit SnufflenoseGopherAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnLoad() override { setReactState(REACT_PASSIVE); }

    void sniffOutTuber()
    {
        auto* instance = dynamic_cast<RazorfenKraulInstanceScript*>(getInstanceScript());
        if (instance == nullptr)
            return;

        if (GameObject* tuber = instance->findBuriedTuber(getCreature()))
        {
            m_tuberGuid = tuber->getGuid();
            getCreature()->getMovementManager()->movePoint(TuberPointId, tuber->GetPosition());
        }
    }

    void OnReachWP(uint32_t type, uint32_t id) override
    {
        if (type != POINT_MOTION_TYPE || id != TuberPointId || m_tuberGuid == 0)
            return;

        if (auto* instance = dynamic_cast<RazorfenKraulInstanceScript*>(getInstanceScript()))
            instance->digOutTuber(m_tuberGuid);

        m_tuberGuid = 0;
    }

private:
    static constexpr uint32_t TuberPointId = 1;
    uint64_t m_tuberGuid = 0;
};

bool SnufflenoseCommand(uint8_t /*effectIndex*/, Spell* spell)
{
    Unit* target = spell->getUnitTarget();
    if (target == nullptr || !target->isCreature())
        return true;

    if (auto* gopher = dynamic_cast<SnufflenoseGopherAI*>(static_cast<Creature*>(target)->GetScript()))
        gopher->sniffOutTuber();

    return true;
}

void SetupRazorfenKraul(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_RAZORFEN_KRAUL, &RazorfenKraulInstanceScript::Create);
    mgr->register_creature_script(CN_WILLIX_THE_IMPORTER, &WillixTheImporterAI::Create);
    mgr->register_creature_script(CN_SNUFFLENOSE_GOPHER, &SnufflenoseGopherAI::Create);
    mgr->register_dummy_spell(SPELL_SNUFFLENOSE_COMMAND, &SnufflenoseCommand);
}
