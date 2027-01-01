/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "DungeonEventScript.h"
#include "Instance_DireMaul.h"

#include "Management/Gossip/GossipMenu.hpp"
#include "Management/Gossip/GossipScript.hpp"
#include "Management/QuestMgr.h"
#include "Movement/MovementManager.h"
#include "Movement/WaypointManager.h"
#include "Server/Script/CreatureAIScript.hpp"
#include "Server/Script/QuestScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Spell/Spell.hpp"

#include <array>
#include <sstream>

using namespace DireMaul;

namespace
{
    constexpr std::array<uint32_t, 5> CrystalGenerators =
    {
        GO_CRYSTAL_GENERATOR_1, GO_CRYSTAL_GENERATOR_2, GO_CRYSTAL_GENERATOR_3, GO_CRYSTAL_GENERATOR_4, GO_CRYSTAL_GENERATOR_5
    };
    constexpr uint32_t AllGeneratorsOff = 0x1F;
    constexpr float GeneratorGuardRange = 20.0f;

    constexpr std::array<uint32_t, 6> GordokGuards =
    {
        CN_GUARD_MOLDAR, CN_GUARD_FENGUS, CN_GUARD_SLIPKIK, CN_CAPTAIN_KROMCRUSH, CN_CHORUSH_THE_OBSERVER, CN_STOMPER_KREEG
    };

    const LocationVector OldIronbarkPosition = { -72.1719f, -283.252f, -57.7497f, 4.08407f };
    const LocationVector MizzlePosition = { 683.296f, 484.384f, 29.544f, 0.0174f };
    const LocationVector NorthEntrance = { 260.0f, -20.0f, 0.0f };

    // The ritual for the dreadsteed
    const LocationVector RitualCenter = { -37.9392f, 812.805f, -29.4525f, 4.81711f };
    const LocationVector DreadsteedPosition = { -39.0447f, 812.591f, -29.4525f, 1.39626f };
    constexpr float RitualRange = 60.0f;
    constexpr float CenterPortalRange = 10.0f;
    constexpr uint32_t RitualBeginMs = 48000;
    constexpr uint32_t WaveMs = 45000;
    constexpr uint32_t LastWaveMs = 17500;
    constexpr uint32_t WaveCount = 9;
    constexpr uint32_t ToolPulseMs = 6000;
    constexpr uint32_t ToolFirstFailMs = 70000;

    struct RitualTool
    {
        uint32_t entry;
        uint32_t spellId;
    };

    // they only work while a warlock keeps them running
    constexpr std::array<RitualTool, 3> RitualTools =
    {{
        { GO_BELL_OF_DETHMOORA, SPELL_RITUAL_BELL_AURA },
        { GO_WHEEL_OF_BLACK_MARCH, SPELL_BLACK_MARCH_BLESSING },
        { GO_DOOMSDAY_CANDLE, SPELL_RITUAL_CANDLE_AURA }
    }};

    void walkPath(Creature* creature, uint32_t pathId)
    {
        if (WaypointPath* path = sWaypointMgr->getCustomScriptWaypointPath(pathId))
            creature->getMovementManager()->movePath(*path, false);
    }
}

class DireMaulInstanceScript : public DungeonEventScript
{
public:
    explicit DireMaulInstanceScript(WorldMap* pMapMgr)
        : DungeonEventScript(pMapMgr,
        {
            GO_FELVINE_SHARD, GO_GORDOK_TRIBUTE, GO_FIXED_TRAP, GO_RITUAL_CIRCLE, GO_RITUAL_SYMBOL_1, GO_RITUAL_SYMBOL_2, GO_RITUAL_SYMBOL_3,
            GO_WHEEL_OF_BLACK_MARCH, GO_DOOMSDAY_CANDLE, GO_BELL_OF_DETHMOORA, GO_DREADSTEED_PORTAL
        })
    {
    }

    static InstanceScript* Create(WorldMap* pMapMgr) { return new DireMaulInstanceScript(pMapMgr); }

    //////////////////////////////////////////////////////////////////////////////////////////
    // hooks

    void OnPlayerEnter(Player* player) override
    {
        // who comes through the north wing does not get past the library before Tendris is dead
        if (player->getDistance(NorthEntrance.x, NorthEntrance.y, player->GetPositionZ()) < 20.0f && !m_isTendrisDead)
            setLibraryBlocked(true);
    }

    void OnPlayerLeave(Player* player) override { player->removeAllAurasById(SPELL_KING_OF_THE_GORDOK); }

    void onGameObjectAdded(GameObject* gameObject) override
    {
        if (gameObject->getEntry() == GO_WEST_LIBRARY_DOOR && m_isLibraryBlocked)
            gameObject->addFlags(GO_FLAG_NOT_SELECTABLE);
    }

    void OnCreaturePushToWorld(Creature* creature) override
    {
        switch (creature->getEntry())
        {
            case CN_PRINCE_TORTHELDRIN:
                if (m_isImmoltharDead)
                    makeHostile(creature);
                break;
            case CN_OLD_IRONBARK:
                if (m_isZevrimDead)
                    m_ironbarkTimer.start(1000);
                break;
            case CN_CHORUSH_THE_OBSERVER:
            case CN_CAPTAIN_KROMCRUSH:
                if (m_isKingDead)
                    creature->setFaction(FACTION_FRIENDLY);
                break;
            default:
                break;
        }
    }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr)
            return;

        switch (const uint32_t entry = victim->getEntry())
        {
            case CN_ZEVRIM_THORNHOOF:
                m_isZevrimDead = true;
                redeemIronbark();
                saveToDB();
                break;
            case CN_ALZZIN_THE_WILDSHAPER:
                m_isAlzzinDead = true;
                openAlzzinLair();
                saveToDB();
                break;
            case CN_TENDRIS_WARPWOOD:
                m_isTendrisDead = true;
                openDoor(GO_WARPWOOD_DOOR);
                setLibraryBlocked(false);
                saveToDB();
                break;
            case CN_ARCANE_ABERRATION:
            case CN_MANA_REMNANT:
                checkGenerators(victim);
                break;
            case CN_IMMOLTHAR:
                m_isImmoltharDead = true;
                hideObjects(GO_PRINCES_CHEST_AURA);
                if (Creature* prince = getLivingCreature(CN_PRINCE_TORTHELDRIN))
                {
                    prince->SendScriptTextChatMessage(SAY_PRINCE_FREE);
                    makeHostile(prince);
                }
                saveToDB();
                break;
            case CN_KING_GORDOK:
                onKingDied();
                break;
            default:
                if (const auto guard = std::ranges::find(GordokGuards, entry); guard != GordokGuards.end())
                {
                    m_deadGuards |= 1U << std::distance(GordokGuards.begin(), guard);
                    saveToDB();
                }
                break;
        }
    }

    void OnGameObjectActivate(GameObject* gameObject, Player* player) override
    {
        for (size_t i = 0; i < RitualTools.size(); ++i)
            if (RitualTools[i].entry == gameObject->getEntry() && m_ritual == RitualState::Running)
                startTool(i, player);
    }

    void onUpdate() override
    {
        if (m_ironbarkTimer.hasElapsed() && getLivingCreature(CN_IRONBARK_THE_REDEEMED) == nullptr)
            redeemIronbark();

        if (m_mizzleTimer.hasElapsed() && getLivingCreature(CN_MIZZLE_THE_CRAFTY) == nullptr)
            spawnCreatureAt(CN_MIZZLE_THE_CRAFTY, MizzlePosition);

        if (m_trapQuestTimer.hasElapsed())
        {
            Player const* player = getPlayer(m_trapQuestPlayer);
            if (player != nullptr && !player->hasQuestInQuestLog(QUEST_A_BROKEN_TRAP))
            {
                showObjects(GO_FIXED_TRAP);
                m_trapTimer.start(500);
            }
        }

        if (m_trapTimer.hasElapsed())
            checkTrap();

        if (m_ritual == RitualState::Running)
            updateRitual();

        if (m_dreadsteedTimer.hasElapsed())
            spawnCreatureAt(CN_XOROTHIAN_DREADSTEED, DreadsteedPosition);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // East

    void breakAlzzinWall() { openDoor(GO_CRUMBLE_WALL); }

    void onIronbarkOpensDoor()
    {
        m_isConservatoryOpen = true;
        openDoor(GO_CONSERVATORY_DOOR);
        saveToDB();
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // North

    void showTribute() { showObjects(GO_GORDOK_TRIBUTE); }

    // the quest also reports when everything for it was collected, the trap is only set after the reward
    void onTrapQuest(Player const* player)
    {
        m_trapQuestPlayer = player->getGuid();
        m_trapQuestTimer.start(1000);
    }

    // he lets the new king pass
    void onNewKing()
    {
        if (Creature* slipkik = getLivingCreature(CN_GUARD_SLIPKIK))
            slipkik->setFaction(FACTION_OGRE);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Dreadsteed

    void startRitual()
    {
        if (m_ritual != RitualState::Waiting)
            return;

        if (spawnCreatureAt(CN_JEEVEE, RitualCenter) == nullptr)
            return;

        m_ritual = RitualState::Running;
        m_wave = 0;
        m_runningTools = {};
        m_ritualTimer.start(RitualBeginMs);
        m_toolFailTimer.start(ToolFirstFailMs);
    }

    // J'eevee puts them up one by one
    void placeTool(size_t index)
    {
        if (m_ritual != RitualState::Running)
            return;

        showObjects(RitualTools[index].entry);
        startTool(index, findLivingPlayer(RitualCenter, RitualRange));
    }

    void callDreadsteed()
    {
        if (m_ritual != RitualState::Ready || getLivingCreature(CN_XOROTHIAN_DREADSTEED) != nullptr || getLivingCreature(CN_DREADSTEED_SPIRIT) != nullptr)
            return;

        hideObjects(GO_RITUAL_CIRCLE);
        for (GameObject* portal : getGameObjectsSetForEntry(GO_DREADSTEED_PORTAL))
            if (portal->getDistance(RitualCenter) <= CenterPortalRange)
                setGameObjectHidden(portal, false);

        m_dreadsteedTimer.start(7000);
    }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t flags = 0;
        if (!(data >> flags >> m_offGenerators >> m_deadGuards))
            return;

        m_isZevrimDead = (flags & 0x01) != 0;
        m_isConservatoryOpen = (flags & 0x02) != 0;
        m_isAlzzinDead = (flags & 0x04) != 0;
        m_isTendrisDead = (flags & 0x08) != 0;
        m_isImmoltharDead = (flags & 0x10) != 0;
        m_isKingDead = (flags & 0x20) != 0;

        if (m_isConservatoryOpen)
            openDoor(GO_CONSERVATORY_DOOR);

        if (m_isAlzzinDead)
            openAlzzinLair();

        if (m_isTendrisDead)
            openDoor(GO_WARPWOOD_DOOR);

        if (m_isImmoltharDead)
            hideObjects(GO_PRINCES_CHEST_AURA);

        // he still has the tribute for the group
        if (m_isKingDead)
            m_mizzleTimer.start(5000);

        for (size_t i = 0; i < CrystalGenerators.size(); ++i)
            if ((m_offGenerators & (1U << i)) != 0)
                openDoor(CrystalGenerators[i]);

        if (m_offGenerators == AllGeneratorsOff)
            openDoor(GO_FORCE_FIELD);
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        const uint32_t flags = (m_isZevrimDead ? 0x01 : 0) | (m_isConservatoryOpen ? 0x02 : 0) | (m_isAlzzinDead ? 0x04 : 0)
            | (m_isTendrisDead ? 0x08 : 0) | (m_isImmoltharDead ? 0x10 : 0) | (m_isKingDead ? 0x20 : 0);

        data << flags << ' ' << m_offGenerators << ' ' << m_deadGuards << ' ';
    }

private:
    enum class RitualState : uint8_t
    {
        Waiting,
        Running,
        Ready       // the circle is open, the dreadsteed can be called
    };

    //////////////////////////////////////////////////////////////////////////////////////////
    // East

    // Old Ironbark is himself again after the death of Zevrim
    void redeemIronbark()
    {
        if (m_isConservatoryOpen)
            return;

        LocationVector position = OldIronbarkPosition;
        for (Creature* ironbark : getCreatureSetForEntry(CN_OLD_IRONBARK))
        {
            position = ironbark->GetPosition();
            ironbark->despawn(0, 0);
        }

        if (Creature* ironbark = spawnCreatureAt(CN_IRONBARK_THE_REDEEMED, position))
            ironbark->SendScriptTextChatMessage(SAY_IRONBARK_REDEEMED);
    }

    void openAlzzinLair()
    {
        openDoor(GO_CRUMBLE_WALL);
        openDoor(GO_CORRUPTED_VINE);
        showObjects(GO_FELVINE_SHARD);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // West

    void setLibraryBlocked(bool isBlocked)
    {
        if (m_isLibraryBlocked == isBlocked)
            return;

        m_isLibraryBlocked = isBlocked;
        for (GameObject* door : getGameObjectsSetForEntry(GO_WEST_LIBRARY_DOOR))
        {
            if (isBlocked)
                door->addFlags(GO_FLAG_NOT_SELECTABLE);
            else
                door->removeFlags(GO_FLAG_NOT_SELECTABLE);
        }
    }

    static void makeHostile(Creature* creature)
    {
        creature->removeUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT);
        creature->setFaction(FACTION_MONSTER);
    }

    GameObject* getGameObject(uint32_t entry)
    {
        const auto gameObjects = getGameObjectsSetForEntry(entry);
        return gameObjects.empty() ? nullptr : *gameObjects.begin();
    }

    // a guard belongs to the generator it stands at, no matter where it was killed
    static bool isGuardOf(Creature const* guard, GameObject const* generator)
    {
        const LocationVector post = guard->GetSpawnPosition();
        return generator->getDistance(post.x, post.y, generator->GetPositionZ()) <= GeneratorGuardRange;
    }

    void checkGenerators(Creature const* deadGuard)
    {
        for (size_t i = 0; i < CrystalGenerators.size(); ++i)
        {
            const uint32_t generatorBit = 1U << i;
            GameObject* generator = getGameObject(CrystalGenerators[i]);
            if ((m_offGenerators & generatorBit) != 0 || generator == nullptr || !isGuardOf(deadGuard, generator))
                continue;

            for (const uint32_t entry : { CN_ARCANE_ABERRATION, CN_MANA_REMNANT })
                for (Creature const* guard : getCreatureSetForEntry(entry))
                    if (guard != deadGuard && guard->isAlive() && isGuardOf(guard, generator))
                        return;

            m_offGenerators |= generatorBit;
            openDoor(CrystalGenerators[i]);

            if (m_offGenerators == AllGeneratorsOff)
                freeImmolthar();

            saveToDB();
            return;
        }
    }

    void freeImmolthar()
    {
        openDoor(GO_FORCE_FIELD);

        Creature* immolthar = getLivingCreature(CN_IMMOLTHAR);
        if (immolthar == nullptr)
            return;

        bool hasSpoken = false;
        for (Creature* summoner : getCreatureSetForEntry(CN_HIGHBORNE_SUMMONER))
        {
            if (!summoner->isAlive())
                continue;

            if (!hasSpoken)
                summoner->SendScriptTextChatMessage(SAY_SUMMONER_DEMON_LOOSE);

            hasSpoken = true;
            summoner->getAIInterface()->attackStartIfCan(immolthar);
        }
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // North

    void onKingDied()
    {
        m_isKingDead = true;

        for (const uint32_t entry : { CN_CAPTAIN_KROMCRUSH, CN_CHORUSH_THE_OBSERVER })
        {
            Creature* ogre = getLivingCreature(entry);
            if (ogre == nullptr)
                continue;

            if (entry == CN_CHORUSH_THE_OBSERVER)
                ogre->SendScriptTextChatMessage(SAY_CHORUSH_KING_DEAD);

            ogre->setFaction(FACTION_FRIENDLY);
            if (ogre->isInCombat())
                ogre->getAIInterface()->enterEvadeMode();
        }

        if (getLivingCreature(CN_CHORUSH_THE_OBSERVER) != nullptr || (m_deadGuards & 0x10) != 0)
            spawnCreatureAt(CN_MIZZLE_THE_CRAFTY, MizzlePosition);

        saveToDB();
    }

    // Slip'kik walks over the repaired trap on his round
    void checkTrap()
    {
        GameObject* trap = getGameObject(GO_FIXED_TRAP);
        Creature* slipkik = getLivingCreature(CN_GUARD_SLIPKIK);
        if (trap == nullptr || slipkik == nullptr)
            return;

        if (slipkik->getDistance(trap) > 3.0f || slipkik->isInCombat())
        {
            m_trapTimer.start(500);
            return;
        }

        slipkik->castSpell(slipkik, SPELL_ICE_LOCK, true);
        slipkik->SendScriptTextChatMessage(SAY_SLIPKIK_TRAP);
        slipkik->addUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT);
        slipkik->stopMoving();
        hideObjects(GO_FIXED_TRAP);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Dreadsteed

    struct RunningTool
    {
        bool isRunning = false;
        uint64_t userGuid = 0;
        EventTimer pulse;
    };

    void startTool(size_t index, Player* user)
    {
        RunningTool& tool = m_runningTools[index];
        tool.isRunning = true;
        tool.userGuid = user != nullptr ? user->getGuid() : 0;
        tool.pulse.start(1);
        setObjectState(RitualTools[index].entry, GO_STATE_OPEN);
    }

    void stopTool(size_t index)
    {
        m_runningTools[index].isRunning = false;
        m_runningTools[index].pulse.stop();
        setObjectState(RitualTools[index].entry, GO_STATE_CLOSED);
    }

    void updateRitual()
    {
        for (size_t i = 0; i < RitualTools.size(); ++i)
        {
            RunningTool& tool = m_runningTools[i];
            if (!tool.isRunning || !tool.pulse.hasElapsed())
                continue;

            if (GameObject* gameObject = getGameObject(RitualTools[i].entry))
                if (Player* user = getPlayer(tool.userGuid))
                    gameObject->CastSpell(user->getGuid(), RitualTools[i].spellId);

            tool.pulse.start(ToolPulseMs);
        }

        const bool isAnyRunning = std::ranges::any_of(m_runningTools, [](RunningTool const& tool) { return tool.isRunning; });
        const bool isJeeveeHere = getLivingCreature(CN_JEEVEE) != nullptr;
        if ((!isJeeveeHere && !isAnyRunning) || findLivingPlayer(RitualCenter, RitualRange * 2.0f) == nullptr)
        {
            endRitual(false);
            return;
        }

        // every now and then one of them stops
        if (m_toolFailTimer.hasElapsed())
        {
            std::vector<size_t> running;
            for (size_t i = 0; i < m_runningTools.size(); ++i)
                if (m_runningTools[i].isRunning)
                    running.push_back(i);

            if (!running.empty())
                stopTool(running[Util::getRandomUInt(0, static_cast<uint32_t>(running.size() - 1))]);

            m_toolFailTimer.start(Util::getRandomUInt(30000, 45000));
        }

        if (m_ritualTimer.hasElapsed())
            nextWave();
    }

    void nextWave()
    {
        if (m_wave == WaveCount)
        {
            endRitual(true);
            return;
        }

        if (m_wave == 0)
        {
            showObjects(GO_RITUAL_CIRCLE);
            for (GameObject* portal : getOuterPortals())
                setGameObjectHidden(portal, false);
        }

        // three symbols around the circle for each three waves
        if (m_wave % 3 == 0)
            showObjects(GO_RITUAL_SYMBOL_1 + m_wave / 3);

        ++m_wave;
        for (uint32_t i = 0; i < 8 + m_wave; ++i)
            callDemon(CN_XOROTHIAN_IMP);

        for (uint32_t i = 0; i < (m_wave < 8 ? 1U : 2U); ++i)
            callDemon(CN_DREAD_GUARD);

        m_ritualTimer.start(m_wave == WaveCount ? LastWaveMs : WaveMs);
    }

    // the one in the middle is for the dreadsteed
    std::vector<GameObject*> getOuterPortals()
    {
        std::vector<GameObject*> portals;
        for (GameObject* portal : getGameObjectsSetForEntry(GO_DREADSTEED_PORTAL))
            if (portal->getDistance(RitualCenter) > CenterPortalRange)
                portals.push_back(portal);

        return portals;
    }

    void callDemon(uint32_t entry)
    {
        const auto portals = getOuterPortals();
        if (portals.empty())
            return;

        GameObject const* portal = portals[Util::getRandomUInt(0, static_cast<uint32_t>(portals.size() - 1))];
        Creature* demon = spawnCreatureAt(entry, portal->GetPosition());
        if (demon == nullptr)
            return;

        m_demons.push_back(demon->getGuid());
        demon->SetSpawnLocation(RitualCenter);

        // the ground between the portals and the middle lies lower
        demon->getMovementManager()->movePoint(1, (demon->GetPositionX() + RitualCenter.x) / 2.0f, (demon->GetPositionY() + RitualCenter.y) / 2.0f, -32.0f);
    }

    void endRitual(bool isDone)
    {
        m_ritualTimer.stop();
        m_toolFailTimer.stop();

        for (const uint64_t guid : m_demons)
        {
            Creature* demon = getCreatureByGuid(WoWGuid(guid));
            if (demon == nullptr || !demon->isAlive())
                continue;

            demon->castSpell(demon, SPELL_DEMON_TELEPORT, true);
            demon->despawn(1000, 0);
        }

        m_demons.clear();

        for (size_t i = 0; i < RitualTools.size(); ++i)
        {
            stopTool(i);
            hideObjects(RitualTools[i].entry);
        }

        for (const uint32_t entry : { GO_RITUAL_SYMBOL_1, GO_RITUAL_SYMBOL_2, GO_RITUAL_SYMBOL_3, GO_DREADSTEED_PORTAL })
            hideObjects(entry);

        despawnCreatures({ CN_JEEVEE });

        if (isDone)
        {
            m_ritual = RitualState::Ready;
            openDoor(GO_RITUAL_CIRCLE);
        }
        else
        {
            m_ritual = RitualState::Waiting;
            hideObjects(GO_RITUAL_CIRCLE);
        }
    }

    bool m_isZevrimDead = false;
    bool m_isConservatoryOpen = false;
    bool m_isAlzzinDead = false;
    EventTimer m_ironbarkTimer;

    bool m_isTendrisDead = false;
    bool m_isImmoltharDead = false;
    bool m_isLibraryBlocked = false;
    uint32_t m_offGenerators = 0;

    bool m_isKingDead = false;
    uint32_t m_deadGuards = 0;      // a bit for each of GordokGuards
    EventTimer m_mizzleTimer;
    EventTimer m_trapTimer;
    EventTimer m_trapQuestTimer;
    uint64_t m_trapQuestPlayer = 0;

    RitualState m_ritual = RitualState::Waiting;
    uint32_t m_wave = 0;
    std::array<RunningTool, RitualTools.size()> m_runningTools;
    std::vector<uint64_t> m_demons;
    EventTimer m_ritualTimer;
    EventTimer m_toolFailTimer;
    EventTimer m_dreadsteedTimer;
};

namespace
{
    DireMaulInstanceScript* getDireMaul(Object const* object)
    {
        return object != nullptr && object->getWorldMap() != nullptr ? dynamic_cast<DireMaulInstanceScript*>(object->getWorldMap()->getScript()) : nullptr;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// East

// Breaks down the door of the conservatory and dies of it
class IronbarkTheRedeemedAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new IronbarkTheRedeemedAI(creature); }
    explicit IronbarkTheRedeemedAI(Creature* creature) : CreatureAIScript(creature) {}

    void start()
    {
        if (m_step != 0)
            return;

        getCreature()->removeNpcFlags(UNIT_NPC_FLAG_GOSSIP);
        m_step = 1;
        m_stepTimer.start(3000);
    }

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId == PATH_IRONBARK && nodeId == LastPoint)
            m_stepTimer.start(1000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_stepTimer.hasElapsed())
            return;

        switch (m_step++)
        {
            case 1:
                sendDBChatMessage(SAY_IRONBARK_AS_YOU_WISH);
                m_stepTimer.start(4000);
                break;
            case 2:
                walkPath(getCreature(), PATH_IRONBARK);
                break;
            case 3:
                getCreature()->emote(EMOTE_ONESHOT_ATTACKUNARMED);
                m_stepTimer.start(5000);
                break;
            case 4:
                getCreature()->emote(EMOTE_ONESHOT_ATTACKUNARMED);
                m_stepTimer.start(3000);
                break;
            case 5:
                if (auto* direMaul = getDireMaul(getCreature()))
                    direMaul->onIronbarkOpensDoor();
                m_stepTimer.start(5000);
                break;
            case 6:
                getCreature()->setStandState(STANDSTATE_DEAD);
                m_stepTimer.start(11000);
                break;
            default:
                despawn(0, 0);
                break;
        }
    }

private:
    static constexpr uint32_t LastPoint = 5;

    uint8_t m_step = 0;
    EventTimer m_stepTimer;
};

class IronbarkTheRedeemedGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        GossipMenu menu(object->getGuid(), GOSSIP_IRONBARK);
        menu.addItem(GOSSIP_ICON_CHAT, 0, 1, "Thank you, Ironbark. We are ready for you to open the door.");
        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t /*id*/, const char* /*enteredCode*/, uint32_t /*gossipId*/) override
    {
        GossipMenu::senGossipComplete(player);

        if (auto* ironbark = object->isCreature() ? dynamic_cast<IronbarkTheRedeemedAI*>(static_cast<Creature*>(object)->GetScript()) : nullptr)
            ironbark->start();
    }
};

// Breaks through the wall of his lair when he is half dead
class AlzzinTheWildshaperAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new AlzzinTheWildshaperAI(creature); }
    explicit AlzzinTheWildshaperAI(Creature* creature) : CreatureAIScript(creature) {}

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (m_hasBrokenWall || !_isInCombat() || _getHealthPercent() > 50)
            return;

        m_hasBrokenWall = true;
        if (auto* direMaul = getDireMaul(getCreature()))
            direMaul->breakAlzzinWall();
    }

private:
    bool m_hasBrokenWall = false;
};

//////////////////////////////////////////////////////////////////////////////////////////
// West

// Puts up the bell, the wheel and the candle for the ritual
class JeeveeAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new JeeveeAI(creature); }
    explicit JeeveeAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnLoad() override
    {
        // the same imp helps in Scholomance
        if (getDireMaul(getCreature()) == nullptr)
            return;

        m_freeTimer.start(2000);
        m_talkTimer.start(7000);
        walkPath(getCreature(), PATH_JEEVEE);
    }

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId != PATH_JEEVEE || nodeId < 2)
            return;

        m_point = nodeId;
        if (nodeId == LastPoint)
        {
            sendDBChatMessage(SAY_JEEVEE_LEAVES, getNearestPlayer());
            m_leaveTimer.start(5000);
            return;
        }

        getCreature()->castSpell(getCreature(), SPELL_JEEVEE_SUMMONS_OBJECT, false);
        m_placeTimer.start(3000);
        m_talkTimer.start(5000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (m_freeTimer.hasElapsed())
            sendDBChatMessage(SAY_JEEVEE_FREE);

        // he names the next one, after the third there is nothing left to name
        if (m_talkTimer.hasElapsed() && m_point <= 3)
            sendDBChatMessage(SAY_JEEVEE_BELL + m_point - 1);

        if (m_placeTimer.hasElapsed())
            if (auto* direMaul = getDireMaul(getCreature()))
                direMaul->placeTool(m_point - 2);

        if (m_leaveTimer.hasElapsed())
        {
            getCreature()->castSpell(getCreature(), SPELL_SPIRIT_SPAWN_OUT, true);
            despawn(1000, 0);
        }
    }

private:
    static constexpr uint32_t LastPoint = 5;

    uint32_t m_point = 1;
    EventTimer m_freeTimer;
    EventTimer m_talkTimer;
    EventTimer m_placeTimer;
    EventTimer m_leaveTimer;
};

// Go to the middle and stay around it
class RitualDemonAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new RitualDemonAI(creature); }
    explicit RitualDemonAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnReachWP(uint32_t type, uint32_t id) override
    {
        if (type == POINT_MOTION_TYPE)
            m_nextPoint = id + 1;
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (m_nextPoint == 0 || _isInCombat())
            return;

        if (m_nextPoint == 2)
            getMovementManager()->movePoint(2, RitualCenter);
        else
            getMovementManager()->moveRandom(15.0f);

        m_nextPoint = 0;
    }

private:
    uint32_t m_nextPoint = 0;
};

// Leaves its spirit behind, that one teaches the warlock
class XorothianDreadsteedAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new XorothianDreadsteedAI(creature); }
    explicit XorothianDreadsteedAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnDied(Unit* /*killer*/) override
    {
        if (auto* direMaul = getDireMaul(getCreature()))
            direMaul->spawnCreatureAt(CN_DREADSTEED_SPIRIT, getCreature()->GetPosition());
    }
};

bool ReleaseJeevee(uint8_t /*effectIndex*/, Spell* spell)
{
    if (auto* direMaul = getDireMaul(spell->getPlayerCaster()))
        direMaul->startRitual();

    return true;
}

bool SummonXorothianDreadsteed(uint8_t /*effectIndex*/, Spell* spell)
{
    if (auto* direMaul = getDireMaul(spell->getPlayerCaster()))
        direMaul->callDreadsteed();

    return true;
}

//////////////////////////////////////////////////////////////////////////////////////////
// North

// Brings the tribute of the ogres to their new king
class MizzleTheCraftyAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new MizzleTheCraftyAI(creature); }
    explicit MizzleTheCraftyAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnLoad() override
    {
        getCreature()->removeNpcFlags(UNIT_NPC_FLAG_GOSSIP);
        m_talkTimer.start(1000);
        walkPath(getCreature(), PATH_MIZZLE);
    }

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId != PATH_MIZZLE || nodeId != LastPoint)
            return;

        sendDBChatMessage(SAY_MIZZLE_NEW_KING);
        getCreature()->SetSpawnLocation(getCreature()->GetPosition());
        getCreature()->addNpcFlags(UNIT_NPC_FLAG_GOSSIP);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (m_talkTimer.hasElapsed())
            sendDBChatMessage(SAY_MIZZLE_KING_DEAD);
    }

private:
    static constexpr uint32_t LastPoint = 7;

    EventTimer m_talkTimer;
};

class MizzleTheCraftyGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        const bool isKing = player->hasAurasWithId(SPELL_KING_OF_THE_GORDOK);

        GossipMenu menu(object->getGuid(), isKing ? GOSSIP_MIZZLE_TRIBUTE : GOSSIP_MIZZLE_NEW_KING);
        if (isKing)
            menu.addItem(GOSSIP_ICON_CHAT, 0, OptionHenchmen, "Henchmen?  Tribute?");
        else
            menu.addItem(GOSSIP_ICON_CHAT, 0, OptionCrown, "I'm the new king?  What are you talking about?");

        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t id, const char* enteredCode, uint32_t gossipId) override
    {
        switch (id)
        {
            case OptionCrown:
            {
                static_cast<Creature*>(object)->castSpell(player, SPELL_KING_OF_THE_GORDOK, true);
                if (auto* direMaul = getDireMaul(object))
                    direMaul->onNewKing();

                GossipMenu menu(object->getGuid(), GOSSIP_MIZZLE_IS_KING);
                menu.addItem(GOSSIP_ICON_CHAT, 0, OptionBack, "It's good to be the king!  Now, let's get back to what you were talking about before...");
                menu.sendGossipPacket(player);
                break;
            }
            case OptionBack:
                onHello(object, player);
                break;
            case OptionHenchmen:
            {
                GossipMenu menu(object->getGuid(), GOSSIP_MIZZLE_HENCHMEN);
                menu.addItem(GOSSIP_ICON_CHAT, 0, OptionTribute, "Well then... show me the tribute!");
                menu.sendGossipPacket(player);
                break;
            }
            case OptionTribute:
            {
                if (auto* direMaul = getDireMaul(object))
                    direMaul->showTribute();

                GossipMenu menu(object->getGuid(), GOSSIP_MIZZLE_SHOWN);
                menu.sendGossipPacket(player);
                break;
            }
            default:
                GossipScript::onSelectOption(object, player, id, enteredCode, gossipId);
                break;
        }
    }

private:
    enum Option : uint32_t
    {
        OptionCrown = 1,
        OptionBack,
        OptionHenchmen,
        OptionTribute
    };
};

// Believes what an ogre tells him
class CaptainKromcrushAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new CaptainKromcrushAI(creature); }
    explicit CaptainKromcrushAI(Creature* creature) : CreatureAIScript(creature) {}

    void leave()
    {
        if (m_isLeaving || _isInCombat())
            return;

        m_isLeaving = true;
        sendDBChatMessage(SAY_KROMCRUSH_LEAVES);
        getCreature()->castSpell(getCreature(), SPELL_ENRAGE, true);
        getCreature()->removeNpcFlags(UNIT_NPC_FLAG_GOSSIP | UNIT_NPC_FLAG_QUESTGIVER);
        getCreature()->addUnitFlags(UNIT_FLAG_NOT_SELECTABLE | UNIT_FLAG_IGNORE_PLAYER_COMBAT);
        setReactState(REACT_PASSIVE);
        m_walkTimer.start(1000);
    }

    void waypointReached(uint32_t nodeId, uint32_t pathId) override
    {
        if (pathId == PATH_KROMCRUSH && nodeId == LastPoint)
            despawn(1000, 0);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_walkTimer.hasElapsed())
            return;

        getCreature()->removeAllAurasById(SPELL_ENRAGE);
        walkPath(getCreature(), PATH_KROMCRUSH);
    }

private:
    static constexpr uint32_t LastPoint = 25;

    bool m_isLeaving = false;
    EventTimer m_walkTimer;
};

class CaptainKromcrushGossip : public GossipScript
{
public:
    void onHello(Object* object, Player* player) override
    {
        const bool isKing = player->hasAurasWithId(SPELL_KING_OF_THE_GORDOK);

        GossipMenu menu(object->getGuid(), isKing ? GOSSIP_KROMCRUSH_KING : GOSSIP_KROMCRUSH_OGRE);
        sQuestMgr.FillQuestMenu(static_cast<Creature*>(object), player, menu);
        if (isKing)
            menu.addItem(GOSSIP_ICON_CHAT, 0, OptionKing, "So, now that I'm the king... what have you got for me?!");
        else if (player->hasAurasWithId(SPELL_GORDOK_OGRE_SUIT))
            menu.addItem(GOSSIP_ICON_CHAT, 0, OptionPrisoners, "Um, I'm taking some prisoners we found outside before the king for punishment.");

        menu.sendGossipPacket(player);
    }

    void onSelectOption(Object* object, Player* player, uint32_t id, const char* enteredCode, uint32_t gossipId) override
    {
        switch (id)
        {
            case OptionKing:
            {
                GossipMenu menu(object->getGuid(), GOSSIP_KROMCRUSH_TASK);
                menu.addItem(GOSSIP_ICON_CHAT, 0, OptionTask, "This sounds like a task worthy of the new king!");
                menu.sendGossipPacket(player);
                break;
            }
            case OptionTask:
            {
                GossipMenu menu(object->getGuid(), GOSSIP_KROMCRUSH_WORTHY);
                menu.sendGossipPacket(player);
                break;
            }
            case OptionPrisoners:
            {
                GossipMenu menu(object->getGuid(), GOSSIP_KROMCRUSH_PRISONERS);
                menu.addItem(GOSSIP_ICON_CHAT, 0, OptionInsult, "Er... that's how I found them.  I wanted to show the king that they were a threat!  Say Captain... I overheard Guard Fengus calling you a fat, useless gnoll lover!");
                menu.sendGossipPacket(player);
                break;
            }
            case OptionInsult:
                GossipMenu::senGossipComplete(player);
                if (auto* kromcrush = object->isCreature() ? dynamic_cast<CaptainKromcrushAI*>(static_cast<Creature*>(object)->GetScript()) : nullptr)
                    kromcrush->leave();
                break;
            default:
                GossipScript::onSelectOption(object, player, id, enteredCode, gossipId);
                break;
        }
    }

private:
    enum Option : uint32_t
    {
        OptionKing = 1,
        OptionTask,
        OptionPrisoners,
        OptionInsult
    };
};

// The trap in front of Slip'kik is set again with this quest
class ABrokenTrapQuest : public QuestScript
{
public:
    void OnQuestComplete(Player* player, QuestLogEntry* /*questLog*/) override
    {
        if (auto* direMaul = getDireMaul(player))
            direMaul->onTrapQuest(player);
    }
};

void SetupDireMaul(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_DIRE_MAUL, &DireMaulInstanceScript::Create);

    mgr->register_creature_script(CN_IRONBARK_THE_REDEEMED, &IronbarkTheRedeemedAI::Create);
    mgr->register_creature_gossip(CN_IRONBARK_THE_REDEEMED, new IronbarkTheRedeemedGossip());
    mgr->register_creature_script(CN_ALZZIN_THE_WILDSHAPER, &AlzzinTheWildshaperAI::Create);

    mgr->register_creature_script(CN_JEEVEE, &JeeveeAI::Create);
    mgr->register_creature_script(CN_XOROTHIAN_IMP, &RitualDemonAI::Create);
    mgr->register_creature_script(CN_DREAD_GUARD, &RitualDemonAI::Create);
    mgr->register_creature_script(CN_XOROTHIAN_DREADSTEED, &XorothianDreadsteedAI::Create);
    mgr->register_script_effect(SPELL_RELEASE_JEEVEE, &ReleaseJeevee);
    mgr->register_script_effect(SPELL_SUMMON_DREADSTEED, &SummonXorothianDreadsteed);

    mgr->register_creature_script(CN_MIZZLE_THE_CRAFTY, &MizzleTheCraftyAI::Create);
    mgr->register_creature_gossip(CN_MIZZLE_THE_CRAFTY, new MizzleTheCraftyGossip());
    mgr->register_creature_script(CN_CAPTAIN_KROMCRUSH, &CaptainKromcrushAI::Create);
    mgr->register_creature_gossip(CN_CAPTAIN_KROMCRUSH, new CaptainKromcrushGossip());
    mgr->register_quest_script(QUEST_A_BROKEN_TRAP, new ABrokenTrapQuest());
}
