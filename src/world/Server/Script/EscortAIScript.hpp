/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "CreatureAIScript.hpp"

// Base for a creature that a player brings somewhere for a quest. It either walks a path of
// `creature_script_waypoints` or follows the player.
// The quest fails when the creature dies or leaves the world before finishEscort() was called.
class SERVER_DECL EscortAIScript : public CreatureAIScript
{
public:
    explicit EscortAIScript(Creature* creature);

    // called for every point of the path, the id is the one of the table
    virtual void onEscortPoint(uint32_t /*pointId*/) {}

    void waypointReached(uint32_t nodeId, uint32_t pathId) override;
    void AIUpdate(unsigned long timePassed) override;
    void OnDied(Unit* killer) override;
    void OnDespawn() override;

protected:
    bool startEscort(Player* player, uint32_t questId, uint32_t pathId, uint32_t factionId);
    bool startFollowing(Player* player, uint32_t questId, uint32_t factionId);

    // completes the quest for the player and the group members on the same map
    void finishEscort();

    bool isEscortActive() const { return m_escortQuestId != 0; }
    Player* getEscortPlayer() const;

private:
    void beginEscort(Player* player, uint32_t questId, uint32_t factionId);
    void failEscort();
    void clearEscort();

    uint32_t m_escortPlayerGuidLow = 0;
    uint32_t m_escortQuestId = 0;
    uint32_t m_escortPathId = 0;
    uint32_t m_factionBeforeEscort = 0;
    uint32_t m_followCheckMs = 0;
    bool m_isFollowing = false;
};
