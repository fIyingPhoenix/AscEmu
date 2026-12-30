/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "MeetingStoneMgr.hpp"
#include "Server/PacketBroadcast.hpp"

#include "Management/Group.h"
#include "Management/ObjectMgr.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/WorldSession.h"
#include "Server/Packets/SmsgLfgUpdate.h"
#include "Server/Packets/SmsgLfgUpdateQueued.h"
#include "Server/Packets/SmsgLfgLeaderIsLfm.h"
#include "Server/Packets/SmsgLfgPendingInvite.h"
#include "Server/Packets/SmsgLfgPendingMatch.h"
#include "Server/Packets/SmsgMeetingstoneComplete.h"
#include "Server/Packets/SmsgMeetingstoneInProgress.h"
#include "Server/Packets/SmsgMeetingstoneMemberAdded.h"
#include "Server/Packets/SmsgMeetingstoneSetQueue.h"
#include "Server/Packets/MsgLookingForGroup.h"
#include "WoWGuid.hpp"

using namespace AscEmu::Packets;

namespace
{
    constexpr uint32_t UPDATE_INTERVAL = 1000;

    Player* resolvePlayer(uint64_t guid)
    {
        return sObjectMgr.getPlayer(WoWGuid::getLowGuidFromRaw(guid));
    }

    // Adds a packet to the list of things to send, built when the lock is no longer held
    template <typename TPacket, typename TActions, typename... TArgs>
    void queuePacket(TActions& actions, uint64_t playerGuid, TArgs... args)
    {
        actions.emplace_back([playerGuid, args...]
        {
            if (auto* const player = resolvePlayer(playerGuid))
            {
                TPacket managedPacket(args...);
                player->getSession()->sendManagedPacket(managedPacket);
            }
        });
    }

    template <typename TActions>
    void run(TActions const& actions)
    {
        for (auto const& action : actions)
            action();
    }

    uint32_t packSlot(MeetingStoneSlot const& slot)
    {
        return static_cast<uint32_t>(slot.entry) | (static_cast<uint32_t>(slot.type) << 24);
    }
}

MeetingStoneQueue& MeetingStoneQueue::getInstance()
{
    static MeetingStoneQueue mInstance;
    return mInstance;
}

void MeetingStoneQueue::initialize()
{
    std::lock_guard lock(m_mutex);
    m_queuedPlayers.clear();
}

void MeetingStoneQueue::finalize()
{
    std::lock_guard lock(m_mutex);
    m_queuedPlayers.clear();
}

//////////////////////////////////////////////////////////////////////////////////////////
// Update and logout

void MeetingStoneQueue::update(uint32_t diff)
{
    m_updateTimer += diff;
    if (m_updateTimer < UPDATE_INTERVAL)
        return;

    m_updateTimer = 0;

    std::vector<uint64_t> leaderGuids;
    {
        std::lock_guard lock(m_mutex);
        for (auto const& [guid, _] : m_queuedPlayers)
            leaderGuids.push_back(guid);
    }

    struct GroupState
    {
        bool isLeader = true;
        bool isFull = false;
        std::vector<MeetingStoneGroupMember> members;
    };

    std::map<uint64_t, GroupState> states;
    for (const auto guid : leaderGuids)
    {
        auto* const player = resolvePlayer(guid);
        if (player == nullptr)
            continue;

        GroupState state;
        if (auto* const group = player->getGroup())
        {
            std::lock_guard groupLock(group->getLock());
            auto const* leader = group->GetLeader();
            state.isLeader = leader != nullptr && leader->guid == player->getGuidLow();
            state.isFull = group->IsFull();

            for (uint32_t i = 0; i < group->GetSubGroupCount(); ++i)
                for (auto const* info : group->GetSubGroup(i)->getGroupMembers())
                    if (info->guid != player->getGuidLow())
                        state.members.push_back({ WoWGuid(info->guid, 0, HIGHGUID_TYPE_PLAYER).getRawGuid(), info->lastLevel });
        }
        states.emplace(guid, std::move(state));
    }

    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        for (auto& [guid, state] : states)
        {
            const auto itr = m_queuedPlayers.find(guid);
            if (itr == m_queuedPlayers.end())
                continue;

            if (!state.isLeader || state.isFull)
            {
                eraseEntry(itr, state.isFull, actions);
                continue;
            }

            itr->second.members = std::move(state.members);
            updateQueueStatus(guid, actions);
        }
    }

    run(actions);
}

void MeetingStoneQueue::removePlayer(uint64_t playerGuid)
{
    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        if (const auto itr = m_queuedPlayers.find(playerGuid); itr != m_queuedPlayers.end())
            eraseEntry(itr, false, actions);
    }

    run(actions);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Requests of players

void MeetingStoneQueue::setComment(uint64_t playerGuid, std::string const& comment)
{
    std::lock_guard lock(m_mutex);
    if (const auto itr = m_queuedPlayers.find(playerGuid); itr != m_queuedPlayers.end())
        itr->second.comment = comment;
}

void MeetingStoneQueue::setAutoFill(uint64_t playerGuid, bool state)
{
    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        const auto itr = m_queuedPlayers.find(playerGuid);
        if (itr == m_queuedPlayers.end())
            return;

        itr->second.autoFill = state;
        tryFill(playerGuid, false, actions);
    }

    run(actions);
}

void MeetingStoneQueue::setAutoJoin(uint64_t playerGuid, bool state)
{
    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        const auto itr = m_queuedPlayers.find(playerGuid);
        if (itr == m_queuedPlayers.end())
            return;

        itr->second.autoJoin = state;
        tryJoin(playerGuid, false, actions);
    }

    run(actions);
}

void MeetingStoneQueue::setLookingForMore(MeetingStonePlayerInfo info, uint64_t invokerGuid)
{
    const uint64_t leaderGuid = info.leaderGuid;
    const MeetingStoneSlot search = info.more;

    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        const auto [itr, isNew] = m_queuedPlayers.try_emplace(leaderGuid, std::move(info));
        itr->second.more = search;

        if (itr->second.isEmpty())
        {
            eraseEntry(itr, false, actions);
        }
        else
        {
            queueUpdateForAll(leaderGuid, actions);
            if (leaderGuid != invokerGuid)
                queueUpdate(leaderGuid, invokerGuid, actions);

            updateQueueStatus(leaderGuid, actions);
            tryFill(leaderGuid, isNew, actions);
        }
    }

    run(actions);
}

void MeetingStoneQueue::stopLookingForMore(uint64_t playerGuid)
{
    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        const auto itr = m_queuedPlayers.find(playerGuid);
        if (itr == m_queuedPlayers.end())
            return;

        itr->second.more.clear();
        if (itr->second.isEmpty())
        {
            eraseEntry(itr, false, actions);
        }
        else
        {
            queueUpdateForAll(playerGuid, actions);
            updateQueueStatus(playerGuid, actions);
        }
    }

    run(actions);
}

void MeetingStoneQueue::setLookingForGroup(MeetingStonePlayerInfo info, uint8_t slot, uint64_t invokerGuid)
{
    if (slot >= MEETINGSTONE_MAX_LFG_SLOTS)
        return;

    const uint64_t leaderGuid = info.leaderGuid;
    const MeetingStoneSlot search = info.group[slot];

    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        const auto [itr, isNew] = m_queuedPlayers.try_emplace(leaderGuid, std::move(info));

        if (leaderGuid != invokerGuid && itr->second.isLFM())
        {
            // the leader already searches for more members, that search is not changed by a member
            queuePacket<SmsgLfgLeaderIsLfm>(actions, invokerGuid);
            queueUpdate(leaderGuid, invokerGuid, actions);
        }
        else
        {
            itr->second.group[slot] = search;

            if (itr->second.isEmpty())
            {
                eraseEntry(itr, false, actions);
            }
            else
            {
                queueUpdateForAll(leaderGuid, actions);
                updateQueueStatus(leaderGuid, actions);
                tryJoin(leaderGuid, isNew, actions);
            }
        }
    }

    run(actions);
}

void MeetingStoneQueue::stopLookingForGroup(uint64_t leaderGuid)
{
    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        const auto itr = m_queuedPlayers.find(leaderGuid);
        if (itr == m_queuedPlayers.end())
        {
            queueUpdate(leaderGuid, leaderGuid, actions);
        }
        else
        {
            for (auto& slot : itr->second.group)
                slot.clear();

            if (itr->second.isEmpty())
            {
                eraseEntry(itr, false, actions);
            }
            else
            {
                queueUpdateForAll(leaderGuid, actions);
                updateQueueStatus(leaderGuid, actions);
            }
        }
    }

    run(actions);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Matching

void MeetingStoneQueue::tryJoin(uint64_t playerGuid, bool isFirstTry, Actions& actions)
{
    const auto itr = m_queuedPlayers.find(playerGuid);
    if (itr == m_queuedPlayers.end() || !itr->second.autoJoin || itr->second.pendingTransfer)
        return;

    auto& info = itr->second;
    bool isWaiting = false;

    for (auto& [_, otherInfo] : m_queuedPlayers)
    {
        if (!otherInfo.autoFill || !info.isLFG(otherInfo, true))
            continue;

        if (offerMember(otherInfo, info, actions))
            return;

        isWaiting = true;
    }

    if (isWaiting && !isFirstTry)
        queuePacket<SmsgMeetingstoneInProgress>(actions, playerGuid);
}

void MeetingStoneQueue::tryFill(uint64_t leaderGuid, bool isFirstTry, Actions& actions)
{
    const auto itr = m_queuedPlayers.find(leaderGuid);
    if (itr == m_queuedPlayers.end() || !itr->second.autoFill)
        return;

    auto& info = itr->second;
    bool isWaiting = false;

    for (auto& [_, otherInfo] : m_queuedPlayers)
    {
        if (!otherInfo.autoJoin || !otherInfo.isLFG(info, true))
            continue;

        if (!offerMember(info, otherInfo, actions))
            isWaiting = true;
    }

    if (isWaiting && !isFirstTry)
        queuePacket<SmsgMeetingstoneInProgress>(actions, leaderGuid);
}

bool MeetingStoneQueue::offerMember(MeetingStonePlayerInfo& leaderInfo, MeetingStonePlayerInfo& joinerInfo, Actions& actions)
{
    if (leaderInfo.leaderGuid == joinerInfo.leaderGuid || leaderInfo.team != joinerInfo.team)
        return false;

    // one offer at a time, and none for a party that brings its own members
    if (joinerInfo.pendingTransfer || !joinerInfo.members.empty() || joinerInfo.declinedLeaders.contains(leaderInfo.leaderGuid))
        return false;

    // the leader, the members and those who still have to answer
    if (1 + leaderInfo.members.size() + leaderInfo.pendingMembers.size() >= MAX_GROUP_SIZE_PARTY)
        return false;

    const uint32_t entry = leaderInfo.more.entry;

    leaderInfo.pendingMembers.push_back(joinerInfo.leaderGuid);
    joinerInfo.pendingTransfer = true;
    joinerInfo.pendingLeaderGuid = leaderInfo.leaderGuid;
    joinerInfo.pendingEntry = entry;

    queuePacket<SmsgLfgPendingInvite>(actions, joinerInfo.leaderGuid, entry);
    queuePacket<SmsgLfgPendingMatch>(actions, leaderInfo.leaderGuid, entry);
    return true;
}

void MeetingStoneQueue::clearPendingJoin(MeetingStonePlayerInfo& joinerInfo)
{
    if (const auto itr = m_queuedPlayers.find(joinerInfo.pendingLeaderGuid); itr != m_queuedPlayers.end())
        std::erase(itr->second.pendingMembers, joinerInfo.leaderGuid);

    joinerInfo.pendingTransfer = false;
    joinerInfo.pendingLeaderGuid = 0;
    joinerInfo.pendingEntry = 0;
}

void MeetingStoneQueue::acceptPendingJoin(uint64_t playerGuid)
{
    uint64_t leaderGuid = 0;
    {
        std::lock_guard lock(m_mutex);
        const auto itr = m_queuedPlayers.find(playerGuid);
        if (itr == m_queuedPlayers.end() || !itr->second.pendingTransfer)
            return;

        leaderGuid = itr->second.pendingLeaderGuid;
        clearPendingJoin(itr->second);
    }

    auto* const player = resolvePlayer(playerGuid);
    auto* const leader = resolvePlayer(leaderGuid);
    if (player == nullptr || leader == nullptr || player->getGroup() != nullptr)
        return;

    auto* group = leader->getGroup();
    if (group != nullptr && (group->IsFull() || group->isRaidGroup() || group->isBGGroup()))
        return;

    const bool isNewGroup = group == nullptr;
    if (isNewGroup)
    {
        group = sObjectMgr.createGroup();
        group->AddMember(leader->getPlayerInfo());
    }

    if (!group->AddMember(player->getPlayerInfo()))
        return;

    if (isNewGroup)
    {
        SmsgMeetingstoneComplete completePacket;
        leader->getSession()->sendManagedPacket(completePacket);
    }

    SmsgMeetingstoneMemberAdded memberAddedPacket(player->getGuid());
    PacketBroadcast::sendFromGroup(*group, memberAddedPacket, player);

    const bool isFull = group->IsFull();

    Actions actions;
    {
        std::lock_guard lock(m_mutex);

        if (const auto itr = m_queuedPlayers.find(playerGuid); itr != m_queuedPlayers.end())
            eraseEntry(itr, true, actions);

        if (const auto itr = m_queuedPlayers.find(leaderGuid); itr != m_queuedPlayers.end())
        {
            itr->second.members.push_back({ playerGuid, player->getLevel() });

            if (isFull)
            {
                eraseEntry(itr, true, actions);
            }
            else
            {
                queueUpdateForAll(leaderGuid, actions);
                updateQueueStatus(leaderGuid, actions);
            }
        }
    }

    run(actions);
}

void MeetingStoneQueue::declinePendingJoin(uint64_t playerGuid)
{
    Actions actions;
    {
        std::lock_guard lock(m_mutex);
        const auto itr = m_queuedPlayers.find(playerGuid);
        if (itr == m_queuedPlayers.end() || !itr->second.pendingTransfer)
            return;

        const uint64_t leaderGuid = itr->second.pendingLeaderGuid;
        itr->second.declinedLeaders.insert(leaderGuid);
        clearPendingJoin(itr->second);

        // the place is free again, and the player may fit into another party
        tryJoin(playerGuid, true, actions);
        tryFill(leaderGuid, true, actions);
    }

    run(actions);
}

//////////////////////////////////////////////////////////////////////////////////////////
// State of an entry

MeetingStoneQueue::Queue::iterator MeetingStoneQueue::eraseEntry(Queue::iterator itr, bool completed, Actions& actions)
{
    const auto info = std::move(itr->second);
    const uint64_t leaderGuid = itr->first;
    const auto next = m_queuedPlayers.erase(itr);

    if (info.pendingTransfer)
        if (const auto leaderItr = m_queuedPlayers.find(info.pendingLeaderGuid); leaderItr != m_queuedPlayers.end())
            std::erase(leaderItr->second.pendingMembers, leaderGuid);

    for (const auto pendingGuid : info.pendingMembers)
        if (const auto pendingItr = m_queuedPlayers.find(pendingGuid); pendingItr != m_queuedPlayers.end())
            clearPendingJoin(pendingItr->second);

    const auto notify = [&](uint64_t playerGuid)
    {
        if (completed)
            queuePacket<SmsgMeetingstoneComplete>(actions, playerGuid);

        if (info.status)
            queuePacket<SmsgLfgUpdateQueued>(actions, playerGuid, false);

        queueUpdate(leaderGuid, playerGuid, actions);
    };

    notify(leaderGuid);
    for (auto const& member : info.members)
        notify(member.guid);

    return next;
}

void MeetingStoneQueue::queueUpdate(uint64_t leaderGuid, uint64_t playerGuid, Actions& actions) const
{
    bool isQueued = false;
    bool isLfg = false;
    bool isLfm = false;
    uint32_t data = 0;

    if (const auto itr = m_queuedPlayers.find(leaderGuid); itr != m_queuedPlayers.end())
    {
        isQueued = true;
        isLfg = itr->second.isLFG();
        isLfm = itr->second.isLFM();
        data = packSlot(itr->second.more);
    }

    queuePacket<SmsgLfgUpdate>(actions, playerGuid, isQueued, isLfg, isLfm, data);
}

void MeetingStoneQueue::queueUpdateForAll(uint64_t leaderGuid, Actions& actions) const
{
    queueUpdate(leaderGuid, leaderGuid, actions);

    if (const auto itr = m_queuedPlayers.find(leaderGuid); itr != m_queuedPlayers.end())
        for (auto const& member : itr->second.members)
            queueUpdate(leaderGuid, member.guid, actions);
}

void MeetingStoneQueue::updateQueueStatus(uint64_t leaderGuid, Actions& actions)
{
    const auto itr = m_queuedPlayers.find(leaderGuid);
    if (itr == m_queuedPlayers.end())
        return;

    auto& info = itr->second;

    const bool status = (info.isAutoJoin() && info.members.empty()) || (info.isAutoFill() && !info.members.empty());
    if (info.status == status)
        return;

    info.status = status;

    const auto notify = [&](uint64_t playerGuid)
    {
        queuePacket<SmsgLfgUpdateQueued>(actions, playerGuid, status);

        if (status && info.isLFM())
            queuePacket<SmsgMeetingstoneSetQueue>(actions, playerGuid, static_cast<uint32_t>(info.more.entry), static_cast<uint8_t>(MeetingStoneQueueStatus::InQueue));
    };

    notify(leaderGuid);
    for (auto const& member : info.members)
        notify(member.guid);
}

void MeetingStoneQueue::sendListQueryResponse(uint64_t playerGuid, PlayerTeam playerTeam, uint32_t type, uint32_t entry)
{
    auto* const player = resolvePlayer(playerGuid);
    if (player == nullptr)
        return;

    std::vector<MsgLookingForGroupEntry> entries;

    std::unique_lock lock(m_mutex);
    entries.reserve(m_queuedPlayers.size());

    for (auto const& [leaderGuid, info] : m_queuedPlayers)
    {
        if (info.team != playerTeam)
            continue;

        MsgLookingForGroupEntry entry_;
        entry_.guid = leaderGuid;
        entry_.level = info.level;
        entry_.zoneId = info.zoneId;
        entry_.isLFM = info.isLFM(static_cast<uint16_t>(entry), static_cast<uint16_t>(type));

        if (entry_.isLFM)
        {
            entry_.lfmData = packSlot(info.more);
        }
        else
        {
            for (uint8_t i = 0; i < MEETINGSTONE_MAX_LFG_SLOTS; ++i)
                entry_.lfgSlots[i] = packSlot(info.group[i]);
        }

        entry_.comment = info.comment;

        for (auto const& member : info.members)
        {
            if (member.guid != leaderGuid)
                entry_.members.emplace_back(member.guid, member.level);
        }

        entries.push_back(std::move(entry_));
    }

    lock.unlock();

    MsgLookingForGroup managedPacket(type, entry, std::move(entries));
    player->getSession()->sendManagedPacket(managedPacket);
}
