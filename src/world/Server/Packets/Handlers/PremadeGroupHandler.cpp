/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Logging/Logger.hpp"
#include "Management/Group.h"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/LFG/PremadeGroupDefines.hpp"
#include "Management/LFG/PremadeGroupMgr.hpp"
#include "Management/ObjectMgr.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Server/Packets/CmsgLfgListApplyToGroup.h"
#include "Server/Packets/CmsgLfgListCancelApplication.h"
#include "Server/Packets/CmsgLfgListDeclineApplicant.h"
#include "Server/Packets/CmsgLfgListGetStatus.h"
#include "Server/Packets/CmsgLfgListInviteApplicant.h"
#include "Server/Packets/CmsgLfgListInviteResponse.h"
#include "Server/Packets/CmsgLfgListJoin.h"
#include "Server/Packets/CmsgLfgListLeave.h"
#include "Server/Packets/CmsgLfgListSearch.h"
#include "Server/Packets/CmsgLfgListUpdateRequest.h"
#include "Server/Packets/CmsgRequestLfgListBlacklist.h"
#include "Server/Packets/SmsgLfgListApplyToGroupResult.h"
#include "Server/Packets/SmsgLfgListJoinResult.h"
#include "Server/Packets/SmsgLfgListSearchResults.h"
#include "Server/Packets/SmsgLfgListUpdateBlacklist.h"
#include "Server/Packets/SmsgLfgListUpdateStatus.h"
#include "Server/World.h"
#include "Server/WorldSession.h"

#include <cstdint>
#include <mutex>
#include <utility>
#include <vector>

using namespace AscEmu::Packets;

// Every handler of this file runs on the thread of the player of the session. It copies what the manager
// needs from that player and his group, calls the manager and sends the answer to its own client.
// What other players have to be told is sent by the manager.

namespace
{
    /// The roles a class can fill
    uint8_t getPossibleRoles(uint8_t classId)
    {
        switch (classId)
        {
            case WARRIOR:
            case DEATHKNIGHT:
            case DEMONHUNTER:
                return static_cast<uint8_t>(PremadeGroup::ROLE_MASK_TANK | PremadeGroup::ROLE_MASK_DAMAGE);
            case PALADIN:
            case MONK:
            case DRUID:
                return PremadeGroup::ROLE_MASK_ALL;
            case PRIEST:
            case SHAMAN:
            case EVOKER:
                return static_cast<uint8_t>(PremadeGroup::ROLE_MASK_HEALER | PremadeGroup::ROLE_MASK_DAMAGE);
            default:
                return PremadeGroup::ROLE_MASK_DAMAGE;
        }
    }

    /// The mean item level of the equipment slots, shirt and tabard left out. An empty slot counts as 0.
    float getEquippedItemLevel(Player const& player)
    {
        ItemInterface* itemInterface = player.getItemInterface();
        if (itemInterface == nullptr)
            return 0.0f;

        uint32_t levelSum = 0;
        uint32_t slotCount = 0;
        for (int16_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
                continue;

            ++slotCount;

            const Item* item = itemInterface->GetInventoryItem(slot);
            if (item != nullptr && item->getItemProperties() != nullptr)
                levelSum += item->getItemProperties()->ItemLevel;
        }

        return slotCount != 0 ? static_cast<float>(levelSum) / static_cast<float>(slotCount) : 0.0f;
    }

    PremadeGroup::PlayerSnapshot makePlayerSnapshot(Player const& player, WorldSession const& session)
    {
        PremadeGroup::PlayerSnapshot snapshot;
        snapshot.guidLow = player.getGuidLow();
        snapshot.guid = player.getGuid();
        snapshot.level = player.getLevel();
        snapshot.classId = player.getClass();
        snapshot.possibleRoleMask = getPossibleRoles(snapshot.classId);
        snapshot.itemLevel = getEquippedItemLevel(player);
        snapshot.guildId = player.getGuildId();
        snapshot.team = player.getTeam();
        snapshot.virtualRealmAddress = session.getClientProtocol().getVirtualRealmAddress();
        snapshot.canGroupAcrossTeams = session.hasPermissions() || worldConfig.player.isInterfactionGroupEnabled;
        snapshot.isInGroup = player.isInGroup();
        return snapshot;
    }

    /// The group of the player with its members. The lock of the group is held only inside this function.
    PremadeGroup::GroupSnapshot makeGroupSnapshot(Player const& player)
    {
        PremadeGroup::GroupSnapshot snapshot;

        Group* group = player.getGroup();
        if (group == nullptr)
            return snapshot;

        std::lock_guard<std::recursive_mutex> guard(group->getLock());

        snapshot.groupId = group->GetID();
        snapshot.isLeader = group->GetLeader() == player.getPlayerInfo();
        snapshot.isFull = group->IsFull();

        for (uint32_t i = 0; i < group->GetSubGroupCount(); ++i)
        {
            SubGroup* subGroup = group->GetSubGroup(i);
            if (subGroup == nullptr)
                continue;

            for (const CachedCharacterInfo* memberInfo : subGroup->getGroupMembers())
            {
                if (memberInfo == nullptr)
                    continue;

                PremadeGroup::ListingMember member;
                member.guidLow = memberInfo->guid;
                member.guid = PremadeGroupMgr::makePlayerGuid(memberInfo->guid);
                member.guildId = memberInfo->m_guild;
                member.info.classId = memberInfo->cl;
                member.info.role = static_cast<uint8_t>(memberInfo->role & PremadeGroup::ROLE_MASK_ALL);
                member.info.guid = member.guid;
                member.info.level = static_cast<uint8_t>(memberInfo->lastLevel);
                snapshot.members.push_back(member);
            }
        }

        return snapshot;
    }
}

bool WorldSession::joinListedPremadeGroup(uint32_t leaderGuidLow, uint32_t maxPlayers, uint8_t role)
{
    if (_player->getGroup() != nullptr)
        return false;

    Player* leader = sObjectMgr.getPlayer(leaderGuidLow);
    if (leader == nullptr || leader == _player)
        return false;

    if (leader->getTeam() != _player->getTeam() && !hasPermissions() && !worldConfig.player.isInterfactionGroupEnabled)
        return false;

    if (_player->isIgnored(leaderGuidLow))
        return false;

    CachedCharacterInfo* ownInfo = _player->getPlayerInfo();
    if (ownInfo == nullptr || leader->getPlayerInfo() == nullptr)
        return false;

    // the role the leader chose is the role of the new member
    const uint8_t previousRole = ownInfo->role;
    ownInfo->role = role;

    bool isJoined = false;
    Group* group = leader->getGroup();
    if (group == nullptr)
    {
        group = sObjectMgr.createGroup();
        group->AddMember(leader->getPlayerInfo());
        isJoined = group->AddMember(ownInfo);
        if (isJoined)
        {
            group->m_difficulty = leader->m_dungeonDifficulty;
            _player->m_dungeonDifficulty = leader->m_dungeonDifficulty;
            _player->sendDungeonDifficultyPacket();
        }
        else
        {
            // a group of the leader alone is no group
            group->RemovePlayer(leader->getPlayerInfo());
        }
    }
    else if (group->GetLeader() == leader->getPlayerInfo())
    {
        // an activity for more players than a party holds makes the full party a raid
        if (group->IsFull() && !group->isRaidGroup() && maxPlayers > static_cast<uint32_t>(MAX_GROUP_SIZE_PARTY))
            group->ExpandToRaid();

        if (!group->IsFull())
            isJoined = group->AddMember(ownInfo);

        if (isJoined)
        {
            _player->m_dungeonDifficulty = group->m_difficulty;
            _player->sendDungeonDifficultyPacket();
        }
    }

    if (!isJoined)
        ownInfo->role = previousRole;

    return isJoined;
}

void WorldSession::handleLfgListJoin(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::List))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListJoin srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_JOIN: {} (activity).", srlPacket.request.activityId);

    const PremadeGroup::PlayerSnapshot leader = makePlayerSnapshot(*_player, *this);
    const PremadeGroup::GroupSnapshot group = makeGroupSnapshot(*_player);

    PremadeGroup::ListingStatus status;
    const PremadeGroup::Result result = sPremadeGroupMgr.listGroup(leader, group, srlPacket.request, status);

    // only a refused listing has a result of its own, a listed group is told by its status
    if (result != PremadeGroup::RESULT_OK)
    {
        SmsgLfgListJoinResult joinResult(status.ticket, result, 0);
        sendManagedPacket(joinResult);
        return;
    }

    SmsgLfgListUpdateStatus updateStatus(status.ticket, status.request, status.remainingSeconds, PremadeGroup::STATUS_REASON_LISTED, true);
    sendManagedPacket(updateStatus);
}

void WorldSession::handleLfgListUpdateRequest(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::List))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListUpdateRequest srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_UPDATE_REQUEST: {} (ticket).", srlPacket.ticket.id);

    const PremadeGroup::PlayerSnapshot leader = makePlayerSnapshot(*_player, *this);

    PremadeGroup::ListingStatus status;
    uint8_t reason = PremadeGroup::STATUS_REASON_CHANGED;
    if (sPremadeGroupMgr.updateListing(leader, srlPacket.ticket, srlPacket.request, status) != PremadeGroup::RESULT_OK)
    {
        // a refused change: the client is shown the group as it is listed
        if (!sPremadeGroupMgr.getListingStatus(leader.guidLow, status))
            return;

        reason = PremadeGroup::STATUS_REASON_NONE;
    }

    SmsgLfgListUpdateStatus updateStatus(status.ticket, status.request, status.remainingSeconds, reason, true);
    sendManagedPacket(updateStatus);
}

void WorldSession::handleLfgListLeave(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::List))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListLeave srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_LEAVE: {} (ticket).", srlPacket.ticket.id);

    // the manager tells the leader, the applicants and who found the group
    sPremadeGroupMgr.delistGroup(_player->getGuidLow(), srlPacket.ticket);
}

void WorldSession::handleLfgListSearch(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Search))
    {
        // a client whose search is not known is told that nothing was found
        recvPacket.rfinish();

        SmsgLfgListSearchResults managedPacket;
        sendManagedPacket(managedPacket);
        return;
    }

    CmsgLfgListSearch srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_SEARCH: {} (category).", srlPacket.search.categoryId);

    const PremadeGroup::PlayerSnapshot searcher = makePlayerSnapshot(*_player, *this);

    std::vector<PremadeGroup::FoundGroup> groups;
    uint16_t applicationsCount = 0;
    sPremadeGroupMgr.search(searcher, srlPacket.search, groups, applicationsCount);

    std::vector<PremadeGroup::SearchResult> results;
    results.reserve(groups.size());
    for (PremadeGroup::FoundGroup& found : groups)
    {
        const bool isGuildGroup = searcher.guildId != 0 && searcher.guildId == found.leaderGuildId;

        // a private group is for the friends and the guild of its leader
        if (found.result.request.privateGroup && !isGuildGroup && !_player->isFriended(found.leaderGuidLow))
            continue;

        for (PremadeGroup::ListingMember const& member : found.members)
        {
            if (member.guidLow == searcher.guidLow)
                continue;

            if (_player->isFriended(member.guidLow))
                found.result.friendGuids.push_back(member.guid);

            if (searcher.guildId != 0 && searcher.guildId == member.guildId)
                found.result.guildMateGuids.push_back(member.guid);
        }

        found.result.resultId = static_cast<uint32_t>(results.size() + 1);
        found.result.categoryId = static_cast<uint32_t>(srlPacket.search.categoryId);
        results.push_back(std::move(found.result));
    }

    SmsgLfgListSearchResults managedPacket(std::move(results), applicationsCount);
    sendManagedPacket(managedPacket);
}

void WorldSession::handleLfgListApplyToGroup(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Apply))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListApplyToGroup srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_APPLY_TO_GROUP: {} (ticket), {} (activity).", srlPacket.listingTicket.id, srlPacket.activityId);

    const PremadeGroup::PlayerSnapshot applicant = makePlayerSnapshot(*_player, *this);

    PremadeGroup::ApplyOutcome outcome;
    const PremadeGroup::Result result = sPremadeGroupMgr.applyToGroup(applicant, srlPacket.listingTicket, srlPacket.activityId,
        srlPacket.comment, srlPacket.roleMask, outcome);

    if (result != PremadeGroup::RESULT_OK)
    {
        outcome.listingTicket = srlPacket.listingTicket;
        outcome.applicationStatus = PremadeGroup::APPLICATION_STATUS_FAILED;
    }

    SmsgLfgListApplyToGroupResult managedPacket(outcome.applicationTicket, outcome.listingTicket, outcome.inviteExpireSeconds, result,
        outcome.role, outcome.applicationStatus, outcome.group);
    sendManagedPacket(managedPacket);
}

void WorldSession::handleLfgListCancelApplication(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Apply))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListCancelApplication srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_CANCEL_APPLICATION: {} (ticket).", srlPacket.applicationTicket.id);

    sPremadeGroupMgr.cancelApplication(_player->getGuidLow(), srlPacket.applicationTicket);
}

void WorldSession::handleLfgListDeclineApplicant(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Invite))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListDeclineApplicant srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_DECLINE_APPLICANT: {} (ticket), {} (application).", srlPacket.listingTicket.id, srlPacket.applicationTicket.id);

    sPremadeGroupMgr.declineApplicant(_player->getGuidLow(), srlPacket.listingTicket, srlPacket.applicationTicket);
}

void WorldSession::handleLfgListInviteApplicant(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Invite))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListInviteApplicant srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_INVITE_APPLICANT: {} (ticket), {} (application).", srlPacket.listingTicket.id, srlPacket.applicationTicket.id);

    // in a group only its leader invites
    if (_player->isInGroup() && !_player->isGroupLeader())
        return;

    sPremadeGroupMgr.inviteApplicant(_player->getGuidLow(), srlPacket.listingTicket, srlPacket.applicationTicket, srlPacket.roles);
}

void WorldSession::handleLfgListInviteResponse(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Invite))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListInviteResponse srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    sLogger.debugOpcode("Received CMSG_LFG_LIST_INVITE_RESPONSE: {} (application), {} (accept).", srlPacket.applicationTicket.id, srlPacket.accept);

    const uint32_t guidLow = _player->getGuidLow();
    if (!srlPacket.accept)
    {
        sPremadeGroupMgr.finishInviteAnswer(guidLow, srlPacket.applicationTicket, PremadeGroup::APPLICATION_STATUS_INVITE_DECLINED);
        return;
    }

    PremadeGroup::InviteAnswer answer;
    if (!sPremadeGroupMgr.beginInviteAnswer(guidLow, srlPacket.applicationTicket, answer))
        return;

    // the group is joined here, on the thread of the player who joins and with no lock of the manager held
    const bool isJoined = joinListedPremadeGroup(answer.leaderGuidLow, answer.maxPlayers, answer.role);

    sPremadeGroupMgr.finishInviteAnswer(guidLow, srlPacket.applicationTicket,
        isJoined ? PremadeGroup::APPLICATION_STATUS_INVITE_ACCEPTED : PremadeGroup::APPLICATION_STATUS_FAILED);
}

void WorldSession::handleLfgListGetStatus(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Status))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgLfgListGetStatus srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    // a player without a listed group gets no answer
    PremadeGroup::ListingStatus status;
    if (!sPremadeGroupMgr.getListingStatus(_player->getGuidLow(), status))
        return;

    SmsgLfgListUpdateStatus managedPacket(status.ticket, status.request, status.remainingSeconds, PremadeGroup::STATUS_REASON_NONE, true);
    sendManagedPacket(managedPacket);
}

void WorldSession::handleRequestLfgListBlacklist(WorldPacket& recvPacket)
{
    if (!PremadeGroup::isSupported(getClientProtocol(), PremadeGroup::Feature::Status))
    {
        recvPacket.rfinish();
        return;
    }

    CmsgRequestLfgListBlacklist srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    // no activity is closed to a player
    SmsgLfgListUpdateBlacklist managedPacket(std::vector<PremadeGroup::BlacklistEntry>{});
    sendManagedPacket(managedPacket);
}
