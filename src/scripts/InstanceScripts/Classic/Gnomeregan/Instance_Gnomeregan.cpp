/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "Instance_Gnomeregan.h"

#include "Management/Gossip/GossipMenu.hpp"
#include "Management/Gossip/GossipScript.hpp"
#include "Management/QuestProperties.hpp"
#include "Movement/MovementDefines.h"
#include "Movement/MovementManager.h"
#include "Movement/WaypointManager.h"
#include "Objects/GameObject.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Script/EscortAIScript.hpp"
#include "Server/Script/InstanceScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Utilities/Random.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>
#include <vector>

using namespace Gnomeregan;

namespace
{
    bool countDown(uint32_t& timeMs, uint32_t passedMs)
    {
        timeMs = timeMs > passedMs ? timeMs - passedMs : 0;
        return timeMs == 0;
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Collapsed tunnels

    constexpr uint32_t EmiFaction = 113;
    constexpr uint32_t EmiGossipText = 1693;

    constexpr uint32_t EmiPathSouth = 799800;
    constexpr uint32_t EmiPathNorth = 799801;
    constexpr uint32_t GrubbisPath = 736100;
    constexpr uint32_t ChomperPath = 621500;

    enum class EmiAction : uint8_t
    {
        Say,                // value: text
        Emote,              // value: emote
        Work,
        WalkSouth,
        WalkNorth,
        FaceSouth,
        FaceNorth,
        OpenSouth,
        OpenNorth,
        Troggs,             // value: group
        SetCharge,
        BlowSouth,
        BlowNorth,
        ClearCharges
    };

    // what has to happen before the delay of a step runs
    constexpr uint8_t AfterLastStep = 0;
    constexpr uint8_t AfterGrubbis = 255;

    struct EmiStep
    {
        uint8_t after;      // AfterLastStep, AfterGrubbis or the point of her path
        uint32_t delayMs;
        EmiAction action;
        uint32_t value;
    };

    constexpr auto EmiSteps = std::to_array<EmiStep>(
    {
        { AfterLastStep, 1000, EmiAction::Say, SAY_EMI_START },
        { AfterLastStep, 5000, EmiAction::Say, SAY_EMI_INTRO_1 },
        { AfterLastStep, 5000, EmiAction::WalkSouth, 0 },
        { 4, 1000, EmiAction::Say, SAY_EMI_INTRO_2 },
        { 9, 2000, EmiAction::Say, SAY_EMI_INTRO_3 },
        { AfterLastStep, 6000, EmiAction::Say, SAY_EMI_INTRO_4 },
        { AfterLastStep, 9000, EmiAction::FaceSouth, 0 },
        { AfterLastStep, 2000, EmiAction::Say, SAY_EMI_LOOK_SOUTH },
        { AfterLastStep, 5000, EmiAction::Say, SAY_EMI_TROGGS_SOUTH },
        { AfterLastStep, 2000, EmiAction::OpenSouth, 0 },
        { AfterLastStep, 0, EmiAction::Troggs, 0 },

        // two charges at the southern tunnel
        { 11, 0, EmiAction::Work, 0 },
        { AfterLastStep, 15000, EmiAction::SetCharge, 0 },
        { AfterLastStep, 0, EmiAction::Troggs, 1 },
        { 12, 0, EmiAction::Say, SAY_EMI_SECOND_CHARGE },
        { 13, 0, EmiAction::Work, 0 },
        { AfterLastStep, 10000, EmiAction::SetCharge, 0 },
        { AfterLastStep, 0, EmiAction::Troggs, 2 },
        { AfterLastStep, 11000, EmiAction::Say, SAY_EMI_SOUTH_SET },
        { 15, 0, EmiAction::FaceSouth, 0 },
        { AfterLastStep, 0, EmiAction::Say, SAY_EMI_SOUTH_10_SECONDS },
        { AfterLastStep, 5000, EmiAction::Say, SAY_EMI_SOUTH_5_SECONDS },
        { AfterLastStep, 5000, EmiAction::Say, SAY_EMI_SOUTH_FIRE },
        { AfterLastStep, 1000, EmiAction::BlowSouth, 0 },
        { AfterLastStep, 2000, EmiAction::ClearCharges, 0 },
        { AfterLastStep, 3000, EmiAction::Emote, EMOTE_ONESHOT_CHEER },
        { AfterLastStep, 6000, EmiAction::Say, SAY_EMI_SOUTH_DONE },
        { AfterLastStep, 6000, EmiAction::Say, SAY_EMI_LISTEN },
        { AfterLastStep, 3000, EmiAction::FaceNorth, 0 },
        { AfterLastStep, 3000, EmiAction::Say, SAY_EMI_HEARD_NORTH },

        // two charges at the northern tunnel
        { AfterLastStep, 8000, EmiAction::OpenNorth, 0 },
        { AfterLastStep, 0, EmiAction::Troggs, 3 },
        { AfterLastStep, 0, EmiAction::WalkNorth, 0 },
        { AfterLastStep, 0, EmiAction::Say, SAY_EMI_TROGGS_NORTH },
        { 16, 0, EmiAction::Work, 0 },
        { AfterLastStep, 15000, EmiAction::SetCharge, 0 },
        { AfterLastStep, 0, EmiAction::Troggs, 4 },
        { 17, 0, EmiAction::Work, 0 },
        { AfterLastStep, 10000, EmiAction::SetCharge, 0 },
        { AfterLastStep, 0, EmiAction::Troggs, 5 },
        { AfterLastStep, 10000, EmiAction::Say, SAY_EMI_NORTH_SET },
        { 19, 2000, EmiAction::FaceNorth, 0 },
        { AfterLastStep, 0, EmiAction::Say, SAY_EMI_NORTH_10_SECONDS },
        { AfterLastStep, 5000, EmiAction::Say, SAY_EMI_NORTH_5_SECONDS },
        { AfterLastStep, 1000, EmiAction::Troggs, 6 },

        { AfterGrubbis, 1000, EmiAction::FaceNorth, 0 },
        { AfterLastStep, 0, EmiAction::Emote, EMOTE_ONESHOT_CHEER },
        { AfterLastStep, 5000, EmiAction::Say, SAY_EMI_NICE_WORK },
        { AfterLastStep, 5000, EmiAction::Say, SAY_EMI_NORTH_FIRE },
        { AfterLastStep, 2000, EmiAction::Emote, EMOTE_ONESHOT_POINT },
        { AfterLastStep, 1000, EmiAction::BlowNorth, 0 },
        { AfterLastStep, 2000, EmiAction::ClearCharges, 0 },
        { AfterLastStep, 6000, EmiAction::Say, SAY_EMI_NORTH_DONE }
    });

    struct TroggSpawn
    {
        uint8_t group;
        uint32_t entry;
        LocationVector position;
    };

    const auto TroggSpawns = std::to_array<TroggSpawn>(
    {
        // southern tunnel
        { 0, CN_CAVERNDEEP_AMBUSHER, { -566.81f, -111.70f, -151.19f, 5.99f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -568.59f, -113.76f, -151.19f, 0.07f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -570.23f, -116.81f, -151.23f, 0.30f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -550.63f, -108.76f, -153.97f, 0.89f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -558.97f, -115.07f, -151.88f, 0.52f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -556.67f, -112.05f, -152.83f, 0.49f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -552.64f, -113.44f, -153.07f, 0.80f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -549.12f, -112.15f, -153.80f, 0.75f } },
        { 0, CN_CAVERNDEEP_AMBUSHER, { -546.74f, -112.31f, -154.22f, 0.93f } },
        { 1, CN_CAVERNDEEP_AMBUSHER, { -571.41f, -108.77f, -150.65f, 5.48f } },
        { 1, CN_CAVERNDEEP_AMBUSHER, { -573.80f, -106.53f, -150.41f, 5.55f } },
        { 1, CN_CAVERNDEEP_AMBUSHER, { -576.38f, -108.05f, -150.42f, 5.59f } },
        { 1, CN_CAVERNDEEP_AMBUSHER, { -576.70f, -111.74f, -150.65f, 5.76f } },
        { 2, CN_CAVERNDEEP_AMBUSHER, { -571.32f, -114.44f, -151.09f, 6.02f } },
        { 2, CN_CAVERNDEEP_AMBUSHER, { -570.31f, -111.80f, -151.04f, 2.04f } },

        // northern tunnel
        { 3, CN_CAVERNDEEP_AMBUSHER, { -474.60f, -104.07f, -146.05f, 2.34f } },
        { 3, CN_CAVERNDEEP_AMBUSHER, { -477.94f, -108.66f, -145.74f, 1.55f } },
        { 3, CN_CAVERNDEEP_AMBUSHER, { -475.66f, -97.12f, -146.60f, 1.29f } },
        { 3, CN_CAVERNDEEP_AMBUSHER, { -480.52f, -88.41f, -146.38f, 3.00f } },
        { 4, CN_CAVERNDEEP_AMBUSHER, { -474.29f, -105.22f, -145.97f, 2.25f } },
        { 4, CN_CAVERNDEEP_AMBUSHER, { -481.18f, -101.42f, -146.38f, 2.15f } },
        { 4, CN_CAVERNDEEP_BURROWER, { -475.09f, -100.02f, -146.44f, 2.30f } },
        { 4, CN_CAVERNDEEP_AMBUSHER, { -478.86f, -106.93f, -145.85f, 1.66f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -473.88f, -107.40f, -145.84f, 2.02f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -490.51f, -92.73f, -148.10f, 3.05f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -491.40f, -88.25f, -148.04f, 3.56f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -479.14f, -106.23f, -145.91f, 1.73f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -475.32f, -101.48f, -146.27f, 2.23f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -485.16f, -89.57f, -146.93f, 3.07f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -482.25f, -96.81f, -146.66f, 2.30f } },
        { 5, CN_CAVERNDEEP_AMBUSHER, { -477.99f, -92.82f, -146.69f, 3.12f } },
        { 6, CN_GRUBBIS, { -476.38f, -108.19f, -145.78f, 1.92f } },
        { 6, CN_CHOMPER, { -473.13f, -103.09f, -146.12f, 2.04f } }
    });

    //////////////////////////////////////////////////////////////////////////////////////////
    // Bombs of Thermaplugg

    struct GnomeFace
    {
        uint32_t faceEntry;
        uint32_t buttonEntry;       // closes the face again
    };

    constexpr std::array<GnomeFace, 6> GnomeFaces =
    {{
        { 142211, 142214 },
        { 142210, 142215 },
        { 142209, 142216 },
        { 142208, 142217 },
        { 142213, 142218 },
        { 142212, 142219 }
    }};

    constexpr uint8_t FirstGnomeFace = 2;
    constexpr uint32_t FirstBombDelayMs = 3000;
    constexpr float BombDropHeight = -316.26f;

    const LocationVector ThermapluggCenter = { -531.32f, 670.16f, -325.19f };

    // a part of the way from the middle of the room to a face
    LocationVector towardsFace(GameObject const* face, float part, float height)
    {
        return { ThermapluggCenter.x + (face->GetPositionX() - ThermapluggCenter.x) * part,
                 ThermapluggCenter.y + (face->GetPositionY() - ThermapluggCenter.y) * part, height };
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Kernobee

    constexpr uint32_t KernobeeFaction = 113;
    const LocationVector KernobeeExit = { -330.92f, -3.03f, -152.85f };
    const LocationVector KernobeeOutside = { -297.32f, -7.32f, -152.85f };
}

class GnomereganInstanceScript : public InstanceScript
{
public:
    explicit GnomereganInstanceScript(WorldMap* pMapMgr) : InstanceScript(pMapMgr) {}
    static InstanceScript* Create(WorldMap* pMapMgr) { return new GnomereganInstanceScript(pMapMgr); }

    void OnGameObjectPushToWorld(GameObject* gameObject) override
    {
        switch (gameObject->getEntry())
        {
            case GO_RED_ROCKET:
                // hidden with the next update, the object is still on its way into the world
                m_objectsToHide.push_back(gameObject->getGuid());
                break;
            default:
                break;
        }
    }

    void UpdateEvent() override
    {
        for (const uint64_t guid : m_objectsToHide)
        {
            GameObject* gameObject = getGameObjectByGuid(WoWGuid(guid));
            if (gameObject != nullptr && !m_grubbisDone)
                setGameObjectHidden(gameObject, true);
        }

        m_objectsToHide.clear();
    }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr || victim->getEntry() != CN_GRUBBIS || m_grubbisDone)
            return;

        m_grubbisDone = true;
        for (GameObject* rocket : getGameObjectsSetForEntry(GO_RED_ROCKET))
            setGameObjectHidden(rocket, false);

        saveToDB();
    }

    void OnGameObjectActivate(GameObject* gameObject, Player* /*player*/) override
    {
        for (size_t i = 0; i < GnomeFaces.size(); ++i)
            if (GnomeFaces[i].buttonEntry == gameObject->getEntry())
                closeFace(i);
    }

    bool isGrubbisDone() const { return m_grubbisDone; }

    //////////////////////////////////////////////////////////////////////////////////////////
    // explosive charges

    // on the ground in front of her
    void placeCharge(Creature const* creature)
    {
        constexpr float chargeDistance = 1.0f;

        const float orientation = creature->GetOrientation();
        spawnGameObject(GO_EXPLOSIVE_CHARGE, creature->GetPositionX() + chargeDistance * std::cos(orientation),
            creature->GetPositionY() + chargeDistance * std::sin(orientation), creature->GetPositionZ(), orientation, 1);
    }

    void blowCharges()
    {
        for (GameObject* charge : getGameObjectsSetForEntry(GO_EXPLOSIVE_CHARGE))
            charge->sendGameobjectCustomAnim();
    }

    void removeCharges()
    {
        for (GameObject* charge : getGameObjectsSetForEntry(GO_EXPLOSIVE_CHARGE))
            charge->despawn(0, 0);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // gnome faces

    void openFace(size_t index)
    {
        if (m_bombDelayMs[index] != 0)
            return;

        m_bombDelayMs[index] = FirstBombDelayMs;
        setGameObjectStateForEntry(GnomeFaces[index].faceEntry, GO_STATE_OPEN);
    }

    void closeFace(size_t index)
    {
        if (m_bombDelayMs[index] == 0)
            return;

        m_bombDelayMs[index] = 0;
        setGameObjectStateForEntry(GnomeFaces[index].faceEntry, GO_STATE_CLOSED);
    }

    void closeAllFaces()
    {
        for (size_t i = 0; i < GnomeFaces.size(); ++i)
            closeFace(i);
    }

    // the faces that drop a bomb now
    std::vector<GameObject*> updateFaces(uint32_t passedMs)
    {
        std::vector<GameObject*> faces;
        for (size_t i = 0; i < GnomeFaces.size(); ++i)
        {
            if (m_bombDelayMs[i] == 0 || !countDown(m_bombDelayMs[i], passedMs))
                continue;

            m_bombDelayMs[i] = Util::getRandomUInt(10000, 25000);
            for (GameObject* face : getGameObjectsSetForEntry(GnomeFaces[i].faceEntry))
                faces.push_back(face);
        }

        return faces;
    }

    void setFinalChamberLocked(bool locked)
    {
        for (GameObject* door : getGameObjectsSetForEntry(GO_THE_FINAL_CHAMBER))
        {
            if (locked)
                door->addFlags(GO_FLAG_LOCKED);
            else
                door->removeFlags(GO_FLAG_LOCKED);

            door->setState(locked ? GO_STATE_CLOSED : GO_STATE_OPEN);
        }
    }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t grubbisDone = 0;
        if (data >> grubbisDone)
            m_grubbisDone = grubbisDone != 0;
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        data << uint32_t(m_grubbisDone) << ' ';
    }

private:
    bool m_grubbisDone = false;
    std::vector<uint64_t> m_objectsToHide;
    std::array<uint32_t, GnomeFaces.size()> m_bombDelayMs{};      // 0 = the face is closed
};

// Blastmaster Emi Shortfuse closes both tunnels while the group keeps the troggs away from her
class EmiShortfuseAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new EmiShortfuseAI(creature); }
    explicit EmiShortfuseAI(Creature* creature) : CreatureAIScript(creature) {}

    bool isReady()
    {
        return !m_isRunning && isAlive() && getInstance() != nullptr && !getInstance()->isGrubbisDone();
    }

    void start()
    {
        if (!isReady())
            return;

        m_isRunning = true;
        m_step = 0;
        m_stepTimeMs = 0;
        m_lastPoint = 0;

        m_factionBefore = getCreature()->getFactionTemplate();
        getCreature()->setFaction(EmiFaction);
        getCreature()->removeNpcFlags(UNIT_NPC_FLAG_GOSSIP);
    }

    // she does not stop to fight while she sets a charge
    bool canAttackTarget(Unit* /*target*/) override { return !m_isWorking; }

    void OnCombatStart(Unit* target) override
    {
        if (m_isRunning && Util::checkChance(33.0f))
            sendDBChatMessage(Util::checkChance(50.0f) ? SAY_EMI_COMBAT_1 : SAY_EMI_COMBAT_2, target);
    }

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId == EmiPathSouth || pathId == EmiPathNorth)
            m_lastPoint = std::max(m_lastPoint, nodeId);
    }

    void AIUpdate(unsigned long timePassed) override
    {
        // the steps wait for the end of a fight, her path does so as well
        if (!m_isRunning || _isInCombat() || getCreature()->isInEvadeMode())
            return;

        auto passedMs = static_cast<uint32_t>(timePassed);
        while (m_step < EmiSteps.size())
        {
            EmiStep const& step = EmiSteps[m_step];
            if (!isConditionMet(step.after))
                return;

            m_stepTimeMs += passedMs;
            passedMs = 0;
            if (m_stepTimeMs < step.delayMs)
                return;

            m_stepTimeMs = 0;
            ++m_step;
            runStep(step);
        }

        m_isRunning = false;
    }

    void OnDied(Unit* /*killer*/) override { stop(); }
    void OnDespawn() override { stop(); }

private:
    GnomereganInstanceScript* getInstance() { return dynamic_cast<GnomereganInstanceScript*>(getInstanceScript()); }

    bool isConditionMet(uint8_t after)
    {
        switch (after)
        {
            case AfterLastStep:
                return true;
            case AfterGrubbis:
                return getInstance()->isGrubbisDone();
            default:
                return m_lastPoint >= after;
        }
    }

    void runStep(EmiStep const& step)
    {
        auto* instance = getInstance();

        switch (step.action)
        {
            case EmiAction::Say:
                sendDBChatMessage(step.value);
                break;
            case EmiAction::Emote:
                getCreature()->emote(static_cast<EmoteType>(step.value));
                break;
            case EmiAction::Work:
                m_isWorking = true;
                getCreature()->setEmoteState(EMOTE_STATE_USESTANDING);
                break;
            case EmiAction::WalkSouth:
                walk(getCreature(), EmiPathSouth);
                break;
            case EmiAction::WalkNorth:
                walk(getCreature(), EmiPathNorth);
                break;
            case EmiAction::FaceSouth:
                faceCaveIn(GO_CAVE_IN_SOUTH);
                break;
            case EmiAction::FaceNorth:
                faceCaveIn(GO_CAVE_IN_NORTH);
                break;
            case EmiAction::OpenSouth:
                instance->setGameObjectStateForEntry(GO_CAVE_IN_SOUTH, GO_STATE_OPEN);
                break;
            case EmiAction::OpenNorth:
                instance->setGameObjectStateForEntry(GO_CAVE_IN_NORTH, GO_STATE_OPEN);
                break;
            case EmiAction::Troggs:
                callTroggs(step.value);
                break;
            case EmiAction::SetCharge:
                stopWorking();
                instance->placeCharge(getCreature());
                break;
            case EmiAction::BlowSouth:
                blow(SPELL_EXPLOSION_SOUTH, GO_CAVE_IN_SOUTH);
                break;
            case EmiAction::BlowNorth:
                blow(SPELL_EXPLOSION_NORTH, GO_CAVE_IN_NORTH);
                getCreature()->castSpell(getCreature(), SPELL_RED_FIREWORK, true);
                break;
            case EmiAction::ClearCharges:
                instance->removeCharges();
                break;
        }
    }

    static void walk(Creature* creature, uint32_t pathId)
    {
        if (WaypointPath* path = sWaypointMgr->getCustomScriptWaypointPath(pathId))
            creature->getMovementManager()->movePath(*path, false);
    }

    void stopWorking()
    {
        m_isWorking = false;
        getCreature()->setEmoteState(EMOTE_ONESHOT_NONE);
    }

    GameObject* getCaveIn(uint32_t entry) { return findNearestGameObject(entry, 150.0f); }

    void faceCaveIn(uint32_t entry)
    {
        if (GameObject* caveIn = getCaveIn(entry))
            getCreature()->setFacingToObject(caveIn);
    }

    void blow(uint32_t spellId, uint32_t caveInEntry)
    {
        getCreature()->castSpell(getCreature(), spellId, true);
        getInstance()->blowCharges();
        getInstance()->setGameObjectStateForEntry(caveInEntry, GO_STATE_CLOSED);
    }

    void callTroggs(uint32_t group)
    {
        for (TroggSpawn const& spawn : TroggSpawns)
        {
            if (spawn.group != group)
                continue;

            Creature* trogg = summonCreature(spawn.entry, spawn.position, DEAD_DESPAWN);
            if (trogg == nullptr)
                continue;

            m_troggGuids.push_back(trogg->getGuid());

            switch (spawn.entry)
            {
                case CN_GRUBBIS:
                    trogg->SendScriptTextChatMessage(SAY_GRUBBIS_SPAWN);
                    walk(trogg, GrubbisPath);
                    break;
                case CN_CHOMPER:
                    walk(trogg, ChomperPath);
                    break;
                default:
                    // through the hole into the cave
                    if (GameObject* caveIn = getCaveIn(group < 3 ? GO_CAVE_IN_SOUTH : GO_CAVE_IN_NORTH))
                        trogg->getMovementManager()->movePoint(1, caveIn->GetPosition());
                    break;
            }
        }
    }

    void stop()
    {
        if (!m_isRunning)
            return;

        m_isRunning = false;
        stopWorking();
        getCreature()->setFaction(m_factionBefore);

        auto* instance = getInstance();
        if (instance == nullptr)
            return;

        instance->removeCharges();
        instance->setGameObjectStateForEntry(GO_CAVE_IN_SOUTH, GO_STATE_CLOSED);
        instance->setGameObjectStateForEntry(GO_CAVE_IN_NORTH, GO_STATE_CLOSED);

        for (const uint64_t guid : m_troggGuids)
            if (Creature* trogg = instance->getCreatureByGuid(WoWGuid(guid)))
                trogg->despawn(1000, 0);

        m_troggGuids.clear();
    }

    bool m_isRunning = false;
    bool m_isWorking = false;
    size_t m_step = 0;
    uint32_t m_stepTimeMs = 0;
    uint32_t m_lastPoint = 0;
    uint32_t m_factionBefore = 0;
    std::vector<uint64_t> m_troggGuids;
};

class EmiShortfuseGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        GossipMenu menu(object->getGuid(), EmiGossipText);
        if (auto* emi = getEmi(object); emi != nullptr && emi->isReady())
            menu.addItem(GOSSIP_ICON_CHAT, 0, 1, "I am ready to begin.");

        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t id, const char* /*enteredCode*/, uint32_t /*gossipId*/) override
    {
        GossipMenu::senGossipComplete(player);

        if (auto* emi = getEmi(object); emi != nullptr && id == 1)
            emi->start();
    }

private:
    static EmiShortfuseAI* getEmi(Object* object)
    {
        return object->isCreature() ? dynamic_cast<EmiShortfuseAI*>(static_cast<Creature*>(object)->GetScript()) : nullptr;
    }
};

// Drops out of a gnome face, walks up to Thermaplugg and goes off next to the first player it meets
class WalkingBombAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new WalkingBombAI(creature); }
    explicit WalkingBombAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnLoad() override { setReactState(REACT_PASSIVE); }

    void OnReachWP(uint32_t type, uint32_t id) override
    {
        if (type != POINT_MOTION_TYPE || id != LandingPointId)
            return;

        m_hasLanded = true;
        if (Creature* thermaplugg = findNearestCreature(CN_THERMAPLUGG, 100.0f))
            getMovementManager()->moveFollow(thermaplugg, 0.0f, ChaseAngle(0.0f));
    }

    void AIUpdate(unsigned long timePassed) override
    {
        if (!m_hasLanded || m_hasExploded || !isAlive() || !countDown(m_nextCheckMs, static_cast<uint32_t>(timePassed)))
            return;

        m_nextCheckMs = 500;

        Player* player = getNearestPlayer();
        if (player == nullptr || !player->isAlive() || getCreature()->getDistance(player) > ExplosionRange)
            return;

        m_hasExploded = true;
        getCreature()->castSpell(getCreature(), SPELL_WALKING_BOMB_EFFECT, true);
        despawn(2000, 0);
    }

    static constexpr uint32_t LandingPointId = 1;

private:
    static constexpr float ExplosionRange = 5.0f;

    bool m_hasLanded = false;
    bool m_hasExploded = false;
    uint32_t m_nextCheckMs = 500;
};

class ThermapluggAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new ThermapluggAI(creature); }
    explicit ThermapluggAI(Creature* creature) : CreatureAIScript(creature) {}

    void InitOrReset() override
    {
        m_isSecondPhase = false;
        m_nextKnockAwayMs = Util::getRandomUInt(12000, 20000);
        m_nextFaceMs = Util::getRandomUInt(10000, 15000);
    }

    void OnCombatStart(Unit* /*target*/) override
    {
        sendDBChatMessage(SAY_THERMAPLUGG_AGGRO);

        if (auto* instance = getInstance())
        {
            instance->setFinalChamberLocked(true);
            instance->openFace(FirstGnomeFace);
        }
    }

    void OnCombatStop(Unit* /*target*/) override { endFight(); }
    void OnDied(Unit* /*killer*/) override { endFight(); }

    void OnTargetDied(Unit* target) override
    {
        if (target != nullptr && target->isPlayer())
            sendDBChatMessage(SAY_THERMAPLUGG_KILL);
    }

    void AIUpdate(unsigned long timePassed) override
    {
        auto* instance = getInstance();
        if (instance == nullptr || !isAlive() || !_isInCombat())
            return;

        const auto passedMs = static_cast<uint32_t>(timePassed);

        if (!m_isSecondPhase && _getHealthPercent() < 50)
        {
            m_isSecondPhase = true;
            sendDBChatMessage(SAY_THERMAPLUGG_MACHINES);
        }

        if (countDown(m_nextKnockAwayMs, passedMs))
            knockAway();

        if (countDown(m_nextFaceMs, passedMs))
        {
            instance->openFace(Util::getRandomUInt(0, static_cast<uint32_t>(GnomeFaces.size() - 1)));
            m_nextFaceMs = m_isSecondPhase ? Util::getRandomUInt(6000, 12000) : Util::getRandomUInt(12000, 17000);

            if (Util::checkChance(17.0f))
                sendDBChatMessage(SAY_THERMAPLUGG_BOMBS);
        }

        for (GameObject const* face : instance->updateFaces(passedMs))
            dropBomb(face);
    }

private:
    GnomereganInstanceScript* getInstance() { return dynamic_cast<GnomereganInstanceScript*>(getInstanceScript()); }

    void knockAway()
    {
        if (m_isSecondPhase)
        {
            getCreature()->castSpell(getCreature(), SPELL_KNOCK_AWAY_ALL, false);
            m_nextKnockAwayMs = 12000;
        }
        else
        {
            if (Unit* target = getCreature()->getAIInterface()->getCurrentTarget())
                getCreature()->castSpell(target, SPELL_KNOCK_AWAY, false);

            m_nextKnockAwayMs = Util::getRandomUInt(17000, 20000);
        }
    }

    void dropBomb(GameObject const* face)
    {
        Creature* bomb = summonCreature(CN_WALKING_BOMB, towardsFace(face, 0.65f, BombDropHeight), CORPSE_DESPAWN);
        if (bomb == nullptr)
            return;

        m_bombGuids.push_back(bomb->getGuid());
        bomb->getMovementManager()->movePoint(WalkingBombAI::LandingPointId, towardsFace(face, 0.5f, ThermapluggCenter.z));
    }

    void endFight()
    {
        auto* instance = getInstance();
        if (instance == nullptr)
            return;

        instance->closeAllFaces();
        instance->setFinalChamberLocked(false);

        for (const uint64_t guid : m_bombGuids)
            if (Creature* bomb = instance->getCreatureByGuid(WoWGuid(guid)))
                bomb->despawn(1000, 0);

        m_bombGuids.clear();
    }

    bool m_isSecondPhase = false;
    uint32_t m_nextKnockAwayMs = 0;
    uint32_t m_nextFaceMs = 0;
    std::vector<uint64_t> m_bombGuids;
};

// Quest "A Fine Mess"
class KernobeeAI : public EscortAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new KernobeeAI(creature); }
    explicit KernobeeAI(Creature* creature) : EscortAIScript(creature) {}

    void onQuestAccept(Player* player, QuestProperties const* quest) override
    {
        if (quest->id == QUEST_A_FINE_MESS && startFollowing(player, quest->id, KernobeeFaction))
            getCreature()->setStandState(STANDSTATE_STAND);
    }

    void AIUpdate(unsigned long timePassed) override
    {
        EscortAIScript::AIUpdate(timePassed);

        if (!isEscortActive() || _isInCombat() || getCreature()->getDistance(KernobeeExit) > ExitRange)
            return;

        finishEscort();
        getMovementManager()->movePoint(1, KernobeeOutside);
        despawn(5000, 1000);
    }

private:
    static constexpr float ExitRange = 10.0f;
};

void SetupGnomeregan(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_GNOMEREGAN, &GnomereganInstanceScript::Create);

    mgr->register_creature_script(CN_EMI_SHORTFUSE, &EmiShortfuseAI::Create);
    mgr->register_creature_gossip(CN_EMI_SHORTFUSE, new EmiShortfuseGossip());
    mgr->register_creature_script(CN_THERMAPLUGG, &ThermapluggAI::Create);
    mgr->register_creature_script(CN_WALKING_BOMB, &WalkingBombAI::Create);
    mgr->register_creature_script(CN_KERNOBEE, &KernobeeAI::Create);
}
