/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Setup.h"
#include "DungeonEventScript.h"
#include "Instance_TheTempleOfAtalHakkar.h"

#include "Movement/MovementDefines.h"
#include "Movement/MovementManager.h"
#include "Server/Script/CreatureAIScript.hpp"
#include "Server/Script/ScriptMgr.hpp"
#include "Spell/SpellScript.hpp"
#include "Spell/Spell.hpp"
#include "Spell/SpellAura.hpp"
#include "Utilities/Random.hpp"

#include <array>
#include <iterator>
#include <sstream>

using namespace SunkenTemple;

namespace
{
    constexpr uint32_t StatueCount = 6;
    constexpr uint32_t AllProtectorsDead = 0x3F;
    constexpr uint32_t SuppressionLimitMs = 20000;
    constexpr std::array<uint32_t, 4> EternalFlames = { GO_ETERNAL_FLAME_1, GO_ETERNAL_FLAME_2, GO_ETERNAL_FLAME_3, GO_ETERNAL_FLAME_4 };
    constexpr std::array<uint32_t, 3> StatueTraps = { SPELL_STATUE_POISON, SPELL_STATUE_FIRE, SPELL_STATUE_ICE };

    const LocationVector AtalalarionPosition = { -466.513f, 95.1982f, -189.646f, 0.0349f };
    const LocationVector ShadeOfHakkarPosition = { -466.8673f, 272.31204f, -90.7441f, 3.5255f };
    const LocationVector MalfurionPosition = { -660.5277f, -16.7117f, -90.8357f, 1.6055f };

    struct SuppressorWay
    {
        LocationVector door;
        LocationVector end;
    };

    const std::array<SuppressorWay, 2> SuppressorWays =
    {{
        { { -420.629f, 276.682f, -90.827f, 3.14f }, { -446.197f, 275.329f, -90.674f } },
        { { -512.015f, 276.134f, -90.827f, 0.0f }, { -489.96f, 275.129f, -90.751f } }
    }};
}

class TheTempleOfAtalHakkarInstanceScript : public DungeonEventScript
{
public:
    explicit TheTempleOfAtalHakkarInstanceScript(WorldMap* pMapMgr)
        : DungeonEventScript(pMapMgr, { GO_IDOL_OF_HAKKAR, GO_ATALAI_LIGHT_SMALL, GO_ATALAI_LIGHT_BIG, GO_EVIL_CIRCLE })
    {
        openDoor(GO_HAKKAR_DOOR_1);
        openDoor(GO_HAKKAR_DOOR_2);
        setFlamesUsable(false);
    }

    static InstanceScript* Create(WorldMap* pMapMgr) { return new TheTempleOfAtalHakkarInstanceScript(pMapMgr); }

    void OnCreaturePushToWorld(Creature* creature) override
    {
        switch (creature->getEntry())
        {
            case CN_JAMMALAN:
            case CN_OGOM:
                setProtected(creature, m_deadProtectors != AllProtectorsDead);
                break;
            case CN_SHADE_OF_ERANIKUS:
                setProtected(creature, !m_isJammalanDead);
                break;
            default:
                break;
        }
    }

    void OnCreatureDeath(Creature* victim, Unit* /*killer*/) override
    {
        if (victim == nullptr)
            return;

        const uint32_t entry = victim->getEntry();
        if (entry >= CN_ZOLO && entry <= CN_MIJAN)
        {
            onProtectorDied(entry);
            return;
        }

        switch (entry)
        {
            case CN_JAMMALAN:
                m_isJammalanDead = true;
                for (Creature* eranikus : getCreatureSetForEntry(CN_SHADE_OF_ERANIKUS))
                    setProtected(eranikus, false);
                saveToDB();
                break;
            case CN_ATALALARION:
                m_isAtalalarionDead = true;
                saveToDB();
                break;
            case CN_NIGHTMARE_SUPPRESSOR:
                m_suppressionTimer.stop();
                m_canCallBloodkeeper = true;
                break;
            case CN_AVATAR_OF_HAKKAR:
                m_hakkarEvent = HakkarEvent::Done;
                endHakkarEvent();
                saveToDB();
                break;
            default:
                break;
        }
    }

    void OnCreatureLeaveCombat(Creature* creature) override
    {
        if (m_hakkarEvent != HakkarEvent::Running)
            return;

        switch (creature->getEntry())
        {
            case CN_HAKKARI_MINION:
            case CN_BLOODKEEPER:
            case CN_NIGHTMARE_SUPPRESSOR:
            case CN_AVATAR_OF_HAKKAR:
                if (findLivingPlayer(ShadeOfHakkarPosition, 60.0f) == nullptr)
                    failHakkarEvent();
                break;
            default:
                break;
        }
    }

    void OnGameObjectActivate(GameObject* gameObject, Player* player) override
    {
        const uint32_t entry = gameObject->getEntry();
        if (entry >= GO_ATALAI_STATUE_1 && entry < GO_ATALAI_STATUE_1 + StatueCount)
            useStatue(gameObject, player);
        else if (std::ranges::find(EternalFlames, entry) != EternalFlames.end())
            douseFlame(gameObject);
    }

    void OnAreaTrigger(Player* player, uint32_t areaTriggerId) override
    {
        if (areaTriggerId != AT_SHADE_OF_ERANIKUS || m_hasMalfurionCome)
            return;

        if (!player->hasQuestFinished(QUEST_CHARGE_OF_THE_DRAGONFLIGHTS) || player->hasQuestFinished(QUEST_ERANIKUS_TYRANT_OF_THE_DREAM))
            return;

        m_hasMalfurionCome = spawnCreatureAt(CN_MALFURION_STORMRAGE, MalfurionPosition) != nullptr;
    }

    void onUpdate() override
    {
        if (m_hakkarEvent != HakkarEvent::Running)
            return;

        Creature* shade = getLivingCreature(CN_SHADE_OF_HAKKAR);
        if (shade == nullptr)
            return;

        if (m_suppressionTimer.hasElapsed() && shade->hasAurasWithId(SPELL_SUPPRESSION))
        {
            shade->SendScriptTextChatMessage(SAY_SHADE_FAILED);
            failHakkarEvent();
            return;
        }

        if (m_waveTimer.hasElapsed())
            callWave();

        if (m_suppressorTimer.hasElapsed())
            callSuppressor();
    }

    void startHakkarEvent()
    {
        if (m_hakkarEvent != HakkarEvent::Waiting)
            return;

        if (spawnCreatureAt(CN_SHADE_OF_HAKKAR, ShadeOfHakkarPosition) == nullptr)
            return;

        m_hakkarEvent = HakkarEvent::Running;
        m_dousedFlames = 0;
        m_isFirstWave = true;
        m_canCallBloodkeeper = false;
        m_waveTimer.start(3000);

        showObjects(GO_EVIL_CIRCLE);
        closeDoor(GO_HAKKAR_DOOR_1);
        closeDoor(GO_HAKKAR_DOOR_2);
        setFlamesUsable(true);
    }

    // the priest got through to the shade
    void onSuppressionStarted()
    {
        if (!m_suppressionTimer.isRunning())
            m_suppressionTimer.start(SuppressionLimitMs);
    }

protected:
    void readSaveDataExtended(std::istringstream& data) override
    {
        uint32_t isJammalanDead = 0;
        uint32_t isAtalalarionDead = 0;
        uint32_t isHakkarDone = 0;
        if (!(data >> m_deadProtectors >> isJammalanDead >> isAtalalarionDead >> isHakkarDone))
            return;

        m_isJammalanDead = isJammalanDead != 0;
        m_isAtalalarionDead = isAtalalarionDead != 0;
        if (isHakkarDone != 0)
            m_hakkarEvent = HakkarEvent::Done;

        if (m_deadProtectors == AllProtectorsDead)
            openDoor(GO_JAMMALAN_BARRIER);

        if (m_isAtalalarionDead)
            showAltar();
    }

    void writeSaveDataExtended(std::ostringstream& data) override
    {
        data << m_deadProtectors << ' ' << uint32_t(m_isJammalanDead) << ' ' << uint32_t(m_isAtalalarionDead) << ' '
             << uint32_t(m_hakkarEvent == HakkarEvent::Done) << ' ';
    }

private:
    enum class HakkarEvent : uint8_t
    {
        Waiting,
        Running,
        Done
    };

    static void setProtected(Creature* creature, bool isProtected)
    {
        if (isProtected)
            creature->addUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT);
        else
            creature->removeUnitFlags(UNIT_FLAG_IGNORE_PLAYER_COMBAT);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the six protectors on the balconies

    void onProtectorDied(uint32_t entry)
    {
        if (m_deadProtectors == AllProtectorsDead)
            return;

        m_deadProtectors |= 1U << (entry - CN_ZOLO);
        if (m_deadProtectors == AllProtectorsDead)
        {
            openDoor(GO_JAMMALAN_BARRIER);

            for (Creature* ogom : getCreatureSetForEntry(CN_OGOM))
                setProtected(ogom, false);

            for (Creature* jammalan : getCreatureSetForEntry(CN_JAMMALAN))
            {
                setProtected(jammalan, false);
                jammalan->SendScriptTextChatMessage(SAY_JAMMALAN_INTRO);
            }
        }

        saveToDB();
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the statues around the pit

    void useStatue(GameObject* statue, Player* player)
    {
        if (m_isAtalalarionDead || m_usedStatues == StatueCount)
            return;

        const uint32_t statueIndex = statue->getEntry() - GO_ATALAI_STATUE_1;
        if (statueIndex < m_usedStatues)
            return;

        if (statueIndex != m_usedStatues)
        {
            statue->CastSpell(player->getGuid(), StatueTraps[Util::getRandomUInt(0, static_cast<uint32_t>(StatueTraps.size() - 1))]);
            return;
        }

        ++m_usedStatues;
        showObjectNear(GO_ATALAI_LIGHT_SMALL, statue);

        if (m_usedStatues == StatueCount)
        {
            showAltar();
            spawnCreatureAt(CN_ATALALARION, AtalalarionPosition);
        }
    }

    void showAltar()
    {
        showObjects(GO_IDOL_OF_HAKKAR);
        showObjects(GO_ATALAI_LIGHT_BIG);
    }

    //////////////////////////////////////////////////////////////////////////////////////////
    // the summoning of Hakkar

    void setFlamesUsable(bool usable)
    {
        for (const uint32_t flame : EternalFlames)
            setObjectUsable(flame, usable);
    }

    void douseFlame(GameObject* flame)
    {
        if (m_hakkarEvent != HakkarEvent::Running)
            return;

        const auto flameBit = static_cast<uint8_t>(1U << (flame->getEntry() - GO_ETERNAL_FLAME_1));
        Creature* shade = getLivingCreature(CN_SHADE_OF_HAKKAR);
        if (shade == nullptr || (m_dousedFlames & flameBit) != 0)
            return;

        m_dousedFlames |= flameBit;
        setObjectUsable(flame->getEntry(), false);

        uint32_t dousedCount = 0;
        for (size_t i = 0; i < EternalFlames.size(); ++i)
            dousedCount += (m_dousedFlames >> i) & 1;

        shade->SendScriptTextChatMessage(SAY_SHADE_FLAME_1 + dousedCount - 1);

        if (dousedCount == EternalFlames.size())
            callAvatar(shade);
        else
            m_suppressorTimer.start(Util::getRandomUInt(15000, 45000));
    }

    void callAvatar(Creature* shade)
    {
        m_waveTimer.stop();
        m_suppressorTimer.stop();
        m_suppressionTimer.stop();

        const LocationVector position = shade->GetPosition();
        shade->castSpell(shade, SPELL_SUMMON_HAKKAR, true);
        shade->despawn(0, 0);
        hideObjects(GO_EVIL_CIRCLE);

        if (Creature* avatar = spawnCreatureAt(CN_AVATAR_OF_HAKKAR, position))
        {
            avatar->SendScriptTextChatMessage(SAY_AVATAR_SPAWN);
            avatar->castSpell(avatar, SPELL_AVATAR_SUMMONED, true);
        }
    }

    void callAtCircle(GameObject const* circle, uint32_t entry)
    {
        Creature* creature = spawnCreature(entry, circle->GetPositionX(), circle->GetPositionY(), circle->GetPositionZ(), circle->GetOrientation());
        if (creature == nullptr)
            return;

        if (Player* player = findLivingPlayer(creature->GetPosition(), 60.0f))
            creature->getAIInterface()->attackStartIfCan(player);
    }

    GameObject* getRandomCircle()
    {
        const auto circles = getGameObjectsSetForEntry(GO_EVIL_CIRCLE);
        if (circles.empty())
            return nullptr;

        return *std::next(circles.begin(), Util::getRandomUInt(0, static_cast<uint32_t>(circles.size() - 1)));
    }

    void callWave()
    {
        if (m_isFirstWave)
        {
            for (GameObject const* circle : getGameObjectsSetForEntry(GO_EVIL_CIRCLE))
                callAtCircle(circle, CN_HAKKARI_MINION);

            if (GameObject const* circle = getRandomCircle())
                callAtCircle(circle, CN_BLOODKEEPER);

            m_isFirstWave = false;
            m_waveTimer.start(50000);
            return;
        }

        const uint32_t roll = Util::getRandomUInt(0, 99);
        uint32_t count = roll < 75 ? 1 : roll < 95 ? 2 : 3;

        // the blood that douses a flame comes from the bloodkeepers
        bool isBloodkeeper = m_canCallBloodkeeper && Util::checkChance(30.0f);
        for (; count > 0; --count)
        {
            if (GameObject const* circle = getRandomCircle())
                callAtCircle(circle, isBloodkeeper ? CN_BLOODKEEPER : CN_HAKKARI_MINION);

            if (isBloodkeeper)
            {
                m_canCallBloodkeeper = false;
                isBloodkeeper = false;
            }
        }

        m_waveTimer.start(Util::getRandomUInt(3000, 15000));
    }

    void callSuppressor()
    {
        SuppressorWay const& way = SuppressorWays[Util::getRandomUInt(0, 1)];
        Creature* suppressor = spawnCreatureAt(CN_NIGHTMARE_SUPPRESSOR, way.door);
        if (suppressor == nullptr)
            return;

        suppressor->SendScriptTextChatMessage(SAY_SUPPRESSOR_1 + Util::getRandomUInt(0, 3));
        suppressor->getMovementManager()->movePoint(1, way.end);
    }

    void endHakkarEvent()
    {
        m_waveTimer.stop();
        m_suppressorTimer.stop();
        m_suppressionTimer.stop();

        hideObjects(GO_EVIL_CIRCLE);
        openDoor(GO_HAKKAR_DOOR_1);
        openDoor(GO_HAKKAR_DOOR_2);
        setFlamesUsable(false);
    }

    void failHakkarEvent()
    {
        m_hakkarEvent = HakkarEvent::Waiting;
        endHakkarEvent();
        despawnCreatures({ CN_SHADE_OF_HAKKAR, CN_AVATAR_OF_HAKKAR, CN_NIGHTMARE_SUPPRESSOR });
    }

    uint32_t m_deadProtectors = 0;
    bool m_isJammalanDead = false;
    bool m_isAtalalarionDead = false;
    bool m_hasMalfurionCome = false;
    uint32_t m_usedStatues = 0;

    HakkarEvent m_hakkarEvent = HakkarEvent::Waiting;
    bool m_isFirstWave = true;
    bool m_canCallBloodkeeper = false;
    uint8_t m_dousedFlames = 0;
    EventTimer m_waveTimer;
    EventTimer m_suppressorTimer;
    EventTimer m_suppressionTimer;
};

// Walks up to the shade and holds it back, the event is lost when nobody stops this one
class NightmareSuppressorAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new NightmareSuppressorAI(creature); }
    explicit NightmareSuppressorAI(Creature* creature) : CreatureAIScript(creature) {}

    // comes for the shade, not for the players
    void OnLoad() override { setReactState(REACT_PASSIVE); }

    void OnReachWP(uint32_t type, uint32_t /*id*/) override
    {
        if (type == POINT_MOTION_TYPE)
            m_castTimer.start(1000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!isAlive() || !m_castTimer.hasElapsed())
            return;

        Creature* shade = findNearestCreature(CN_SHADE_OF_HAKKAR, 60.0f);
        auto* instance = dynamic_cast<TheTempleOfAtalHakkarInstanceScript*>(getInstanceScript());
        if (shade == nullptr || instance == nullptr)
            return;

        getCreature()->castSpell(shade, SPELL_SUPPRESSION, true);
        instance->onSuppressionStarted();
    }

private:
    EventTimer m_castTimer;
};

// Tells why Eranikus has to be brought out of the Dream
class MalfurionStormrageAI : public CreatureAIScript
{
public:
    static CreatureAIScript* Create(Creature* creature) { return new MalfurionStormrageAI(creature); }
    explicit MalfurionStormrageAI(Creature* creature) : CreatureAIScript(creature) {}

    void OnLoad() override
    {
        // the same druid stands in Moonglade
        if (getCreature()->GetMapId() != MAP_SUNKEN_TEMPLE)
            return;

        sendDBChatMessage(EMOTE_MALFURION);
        getCreature()->castSpell(getCreature(), SPELL_SPIRIT_SPAWN_IN, true);
        getCreature()->removeNpcFlags(UNIT_NPC_FLAG_QUESTGIVER);
        m_stepTimer.start(3000);
    }

    void AIUpdate(unsigned long /*timePassed*/) override
    {
        if (!m_stepTimer.hasElapsed())
            return;

        switch (m_step++)
        {
            case 0:
                getCreature()->emote(EMOTE_ONESHOT_BOW);
                m_stepTimer.start(2000);
                break;
            case 1:
                sendDBChatMessage(SAY_MALFURION_1);
                m_stepTimer.start(12000);
                break;
            case 2:
                sendDBChatMessage(SAY_MALFURION_2);
                m_stepTimer.start(12000);
                break;
            case 3:
                sendDBChatMessage(SAY_MALFURION_3);
                m_stepTimer.start(11000);
                break;
            case 4:
                sendDBChatMessage(SAY_MALFURION_4);
                m_stepTimer.start(4000);
                break;
            default:
                getCreature()->addNpcFlags(UNIT_NPC_FLAG_QUESTGIVER);
                break;
        }
    }

private:
    uint8_t m_step = 0;
    EventTimer m_stepTimer;
};

// The hex turns its victim against the group when it was not taken off in time
class HexOfJammalan : public SpellScript
{
public:
    void onAuraRemove(Aura* aura, AuraRemoveMode mode) override
    {
        Unit* caster = aura->getUnitCaster();
        if (mode != AURA_REMOVE_ON_EXPIRE || caster == nullptr || !caster->isAlive() || !aura->getOwner()->isAlive())
            return;

        caster->castSpell(aura->getOwner(), SPELL_HEX_TRANSFORM, true);
        caster->castSpell(aura->getOwner(), SPELL_HEX_CHARM, true);
    }
};

// Cast with the egg of Hakkar in the sanctum
bool AwakenTheSoulflayer(uint8_t /*effectIndex*/, Spell* spell)
{
    Player* player = spell->getPlayerCaster();
    if (player == nullptr || player->getWorldMap() == nullptr)
        return true;

    if (auto* instance = dynamic_cast<TheTempleOfAtalHakkarInstanceScript*>(player->getWorldMap()->getScript()))
        instance->startHakkarEvent();

    return true;
}

void SetupTheTempleOfAtalHakkar(ScriptMgr* mgr)
{
    mgr->register_instance_script(MAP_SUNKEN_TEMPLE, &TheTempleOfAtalHakkarInstanceScript::Create);

    mgr->register_creature_script(CN_NIGHTMARE_SUPPRESSOR, &NightmareSuppressorAI::Create);
    mgr->register_creature_script(CN_MALFURION_STORMRAGE, &MalfurionStormrageAI::Create);

    mgr->register_spell_script(SPELL_HEX_OF_JAMMALAN, new HexOfJammalan);
    mgr->register_script_effect(SPELL_AWAKEN_THE_SOULFLAYER, &AwakenTheSoulflayer);
}
