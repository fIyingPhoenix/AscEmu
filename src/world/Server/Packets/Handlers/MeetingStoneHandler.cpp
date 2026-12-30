/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Logging/Logger.hpp"
#include "Management/Group.h"
#include "Management/MeetingStone/MeetingStoneGroupQueue.hpp"
#include "Management/MeetingStone/MeetingStoneMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Objects/GameObject.h"
#include "Objects/GameObjectProperties.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/WorldSession.h"
#include "Server/Packets/CmsgSetLookingForGroup.h"
#include "Server/Packets/MsgLookingForGroup.h"
#include "Server/Packets/SmsgMeetingstoneJoinfailed.h"
#include "WoWGuid.hpp"

#include <mutex>

using namespace AscEmu::Packets;

namespace
{
    constexpr float STONE_USE_DISTANCE = 10.0f;

    // The search belongs to the leader of the group, a player without a group is the own leader
    MeetingStonePlayerInfo createSearch(Player& player)
    {
        MeetingStonePlayerInfo info;
        info.leaderGuid = player.getGuid();
        info.team = player.getTeam();
        info.level = player.getLevel();
        info.zoneId = player.getZoneId();

        auto* const group = player.getGroup();
        if (group == nullptr)
            return info;

        std::lock_guard lock(group->getLock());

        auto const* leader = group->GetLeader();
        if (leader == nullptr)
            return info;

        info.leaderGuid = WoWGuid(leader->guid, 0, HIGHGUID_TYPE_PLAYER).getRawGuid();
        if (info.leaderGuid != player.getGuid())
        {
            info.level = leader->lastLevel;
            info.zoneId = leader->lastZone;
        }

        for (uint32_t i = 0; i < group->GetSubGroupCount(); ++i)
            for (auto const* member : group->GetSubGroup(i)->getGroupMembers())
                if (member->guid != leader->guid)
                    info.members.push_back({ WoWGuid(member->guid, 0, HIGHGUID_TYPE_PLAYER).getRawGuid(), member->lastLevel });

        return info;
    }

    MeetingstoneJoinFailReason checkGroup(Player& player)
    {
        auto* const group = player.getGroup();
        if (group == nullptr)
            return MeetingstoneJoinFailReason::None;

        if (group->isRaidGroup() || group->isBGGroup())
            return MeetingstoneJoinFailReason::RaidGroup;

        if (group->GetLeader() != player.getPlayerInfo())
            return MeetingstoneJoinFailReason::PartyLeader;

        return group->IsFull() ? MeetingstoneJoinFailReason::FullGroup : MeetingstoneJoinFailReason::None;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Meeting stones, 1.x

void WorldSession::handleMeetingStoneJoinOpcode(WorldPacket& recvPacket)
{
    uint64_t stoneGuid = 0;
    recvPacket >> stoneGuid;

    auto* const stone = _player->getWorldMapGameObject(stoneGuid);
    if (stone == nullptr || stone->getGoType() != GAMEOBJECT_TYPE_MEETINGSTONE)
        return;

    if (!_player->isInRange(stone->GetPosition(), STONE_USE_DISTANCE * STONE_USE_DISTANCE))
        return;

    if (const auto reason = checkGroup(*_player); reason != MeetingstoneJoinFailReason::None)
    {
        SmsgMeetingstoneJoinfailed managedPacket(reason);
        sendManagedPacket(managedPacket);
        return;
    }

    if (auto const* properties = stone->GetGameObjectProperties())
        sMeetingStoneGroupQueue.join(*_player, properties->meetingstone.areaId);
}

void WorldSession::handleMeetingStoneLeaveOpcode(WorldPacket& /*recvPacket*/)
{
    sMeetingStoneGroupQueue.leave(*_player);
}

void WorldSession::handleMeetingstoneInfoOpcode(WorldPacket& /*recvPacket*/)
{
    // 1.x asks for its state in the queue when it enters the world, 2.x expects no answer
    if (getClientProtocol().isClassic())
        sMeetingStoneGroupQueue.sendStatus(*_player);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Looking for group, 2.x

void WorldSession::handleSetLookingForGroupOpcode(WorldPacket& recvPacket)
{
    CmsgSetLookingForGroup srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    if (srlPacket.slot >= MEETINGSTONE_MAX_LFG_SLOTS)
        return;

    auto info = createSearch(*_player);
    info.group[srlPacket.slot].set(static_cast<uint16_t>(srlPacket.data & 0xFFFF), static_cast<uint16_t>(srlPacket.data >> 24));
    info.autoJoin = m_meetingStoneAutoJoin;
    info.autoFill = m_meetingStoneAutoFill;

    sMeetingStoneQueue.setLookingForGroup(std::move(info), static_cast<uint8_t>(srlPacket.slot), _player->getGuid());
}

void WorldSession::handleClearLookingForGroupOpcode(WorldPacket& /*recvPacket*/)
{
    sMeetingStoneQueue.stopLookingForGroup(createSearch(*_player).leaderGuid);
}

void WorldSession::handleSetLookingForMoreOpcode(WorldPacket& recvPacket)
{
    uint32_t data = 0;
    recvPacket >> data;

    // only the leader searches for more members
    auto info = createSearch(*_player);
    if (info.leaderGuid != _player->getGuid())
        return;

    info.more.set(static_cast<uint16_t>(data & 0xFFFF), static_cast<uint16_t>(data >> 24));
    info.autoJoin = m_meetingStoneAutoJoin;
    info.autoFill = m_meetingStoneAutoFill;

    sMeetingStoneQueue.setLookingForMore(std::move(info), _player->getGuid());
}

void WorldSession::handleClearLookingForMoreOpcode(WorldPacket& /*recvPacket*/)
{
    sMeetingStoneQueue.stopLookingForMore(_player->getGuid());
}

// The client sends the two automatic settings while it logs in, there may be no player yet

void WorldSession::handleLfgSetAutoJoinOpcode(WorldPacket& /*recvPacket*/)
{
    m_meetingStoneAutoJoin = true;
    if (_player != nullptr)
        sMeetingStoneQueue.setAutoJoin(_player->getGuid(), true);

    SmsgMeetingstoneJoinfailed managedPacket(MeetingstoneJoinFailReason::None);
    sendManagedPacket(managedPacket);
}

void WorldSession::handleLfgClearAutoJoinOpcode(WorldPacket& /*recvPacket*/)
{
    m_meetingStoneAutoJoin = false;
    if (_player != nullptr)
        sMeetingStoneQueue.setAutoJoin(_player->getGuid(), false);
}

void WorldSession::handleLfmSetAutoFillOpcode(WorldPacket& /*recvPacket*/)
{
    const auto result = _player != nullptr ? checkGroup(*_player) : MeetingstoneJoinFailReason::None;
    if (result == MeetingstoneJoinFailReason::None)
    {
        m_meetingStoneAutoFill = true;
        if (_player != nullptr)
            sMeetingStoneQueue.setAutoFill(_player->getGuid(), true);
    }

    SmsgMeetingstoneJoinfailed managedPacket(result);
    sendManagedPacket(managedPacket);
}

void WorldSession::handleLfmClearAutoFillOpcode(WorldPacket& /*recvPacket*/)
{
    m_meetingStoneAutoFill = false;
    if (_player != nullptr)
        sMeetingStoneQueue.setAutoFill(_player->getGuid(), false);
}

void WorldSession::handleAcceptLfgMatchOpcode(WorldPacket& /*recvPacket*/)
{
    sMeetingStoneQueue.acceptPendingJoin(_player->getGuid());
}

void WorldSession::handleDeclineLfgMatchOpcode(WorldPacket& /*recvPacket*/)
{
    sMeetingStoneQueue.declinePendingJoin(_player->getGuid());
}

void WorldSession::handleCancelPendingLfgOpcode(WorldPacket& /*recvPacket*/)
{
    // Real client purpose unclear - nothing to do server-side.
}

void WorldSession::handleMeetingStoneSetCommentOpcode(WorldPacket& recvPacket)
{
    std::string comment;
    recvPacket >> comment;

    sMeetingStoneQueue.setComment(_player->getGuid(), comment);
}

void WorldSession::handleMsgLookingForGroupOpcode(WorldPacket& recvPacket)
{
    MsgLookingForGroup srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sMeetingStoneQueue.sendListQueryResponse(_player->getGuid(), _player->getTeam(), srlPacket.queryType, srlPacket.queryEntry);
}
