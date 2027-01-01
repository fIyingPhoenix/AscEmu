/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "EscortAIScript.hpp"

#include "Logging/Logger.hpp"
#include "Management/Group.h"
#include "Management/ObjectMgr.hpp"
#include "Management/QuestLogEntry.hpp"
#include "Management/QuestProperties.hpp"
#include "Movement/MovementDefines.h"
#include "Movement/MovementManager.h"
#include "Movement/WaypointManager.h"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"

#include <numbers>
#include <vector>

namespace
{
    constexpr uint32_t FollowCheckIntervalMs = 1000;
    constexpr float FollowDistance = 2.0f;

    // the player first, then the group members on the same map
    std::vector<Player*> collectEscortPlayers(Player* player)
    {
        std::vector<Player*> players{ player };

        auto group = player->getGroup();
        if (group == nullptr)
            return players;

        group->Lock();
        for (uint32_t i = 0; i < group->GetSubGroupCount(); ++i)
        {
            for (const auto* memberInfo : group->GetSubGroup(i)->getGroupMembers())
            {
                Player* member = sObjectMgr.getPlayer(memberInfo->guid);
                if (member != nullptr && member != player && member->IsInWorld() && member->getWorldMap() == player->getWorldMap())
                    players.push_back(member);
            }
        }
        group->Unlock();

        return players;
    }
}

EscortAIScript::EscortAIScript(Creature* creature) : CreatureAIScript(creature) {}

void EscortAIScript::waypointReached(uint32_t nodeId, uint32_t pathId)
{
    if (isEscortActive() && pathId == m_escortPathId)
        onEscortPoint(nodeId);
}

void EscortAIScript::OnDied(Unit* /*killer*/)
{
    failEscort();
}

void EscortAIScript::OnDespawn()
{
    failEscort();
}

bool EscortAIScript::startEscort(Player* player, uint32_t questId, uint32_t pathId, uint32_t factionId)
{
    if (player == nullptr || isEscortActive())
        return false;

    WaypointPath* path = sWaypointMgr->getCustomScriptWaypointPath(pathId);
    if (path == nullptr || path->nodes.empty())
    {
        sLogger.failure("EscortAIScript::startEscort : creature {} has no path {} in creature_script_waypoints", getCreature()->getEntry(), pathId);
        return false;
    }

    beginEscort(player, questId, factionId);
    m_escortPathId = pathId;
    getCreature()->getMovementManager()->movePath(*path, false);
    return true;
}

bool EscortAIScript::startFollowing(Player* player, uint32_t questId, uint32_t factionId)
{
    if (player == nullptr || isEscortActive())
        return false;

    beginEscort(player, questId, factionId);
    m_isFollowing = true;
    m_followCheckMs = 0;
    return true;
}

void EscortAIScript::AIUpdate(unsigned long timePassed)
{
    if (!m_isFollowing)
        return;

    const auto passedMs = static_cast<uint32_t>(timePassed);
    if (m_followCheckMs > passedMs)
    {
        m_followCheckMs -= passedMs;
        return;
    }

    m_followCheckMs = FollowCheckIntervalMs;

    Player* player = getEscortPlayer();
    if (player == nullptr || _isInCombat() || getCreature()->isInEvadeMode())
        return;

    // after a fight the creature goes back to where it was, not to where the quest began
    getCreature()->SetSpawnLocation(getCreature()->GetPosition());

    // a fight ends the following, take it up again
    if (getCreature()->getMovementManager()->getCurrentMovementGeneratorType() != FOLLOW_MOTION_TYPE)
        getCreature()->getMovementManager()->moveFollow(player, FollowDistance, ChaseAngle(std::numbers::pi_v<float>));
}

void EscortAIScript::beginEscort(Player* player, uint32_t questId, uint32_t factionId)
{
    m_escortPlayerGuidLow = player->getGuidLow();
    m_escortQuestId = questId;
    m_factionBeforeEscort = getCreature()->getFactionTemplate();

    // the creature leaves when this player does, see Creature::onRemoveInRangeObject
    getCreature()->m_escorter = player;
    getCreature()->removeNpcFlags(UNIT_NPC_FLAG_QUESTGIVER);
    getCreature()->setFaction(factionId);
    getCreature()->getAIInterface()->setAllowedToEnterCombat(true);
}

void EscortAIScript::finishEscort()
{
    if (!isEscortActive())
        return;

    const uint32_t questId = m_escortQuestId;
    Player* player = getEscortPlayer();
    clearEscort();

    if (player == nullptr)
        return;

    for (Player* member : collectEscortPlayers(player))
    {
        auto* questLog = member->getQuestLogByQuestId(questId);
        if (questLog == nullptr || questLog->getQuestState() != QUEST_INCOMPLETE)
            continue;

        questLog->setStateComplete();
        questLog->updatePlayerFields();
        questLog->sendQuestComplete();
    }
}

Player* EscortAIScript::getEscortPlayer() const
{
    Player* player = m_escortPlayerGuidLow != 0 ? sObjectMgr.getPlayer(m_escortPlayerGuidLow) : nullptr;
    return player != nullptr && player->IsInWorld() ? player : nullptr;
}

void EscortAIScript::failEscort()
{
    if (!isEscortActive())
        return;

    const uint32_t questId = m_escortQuestId;
    Player* player = getEscortPlayer();
    clearEscort();

    if (player == nullptr)
        return;

    for (Player* member : collectEscortPlayers(player))
    {
        auto* questLog = member->getQuestLogByQuestId(questId);
        if (questLog != nullptr && questLog->getQuestState() == QUEST_INCOMPLETE)
            questLog->sendQuestFailed();
    }
}

void EscortAIScript::clearEscort()
{
    getCreature()->m_escorter = nullptr;
    getCreature()->setFaction(m_factionBeforeEscort);

    m_escortPlayerGuidLow = 0;
    m_escortQuestId = 0;
    m_escortPathId = 0;
    m_isFollowing = false;
}
