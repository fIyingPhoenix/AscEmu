/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "MeetingStoneGroupQueue.hpp"

#include <algorithm>
#include <array>
#include <set>

#include "Management/Group.h"
#include "Management/ObjectMgr.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/PacketBroadcast.hpp"
#include "Server/Packets/SmsgMeetingstoneComplete.h"
#include "Server/Packets/SmsgMeetingstoneInProgress.h"
#include "Server/Packets/SmsgMeetingstoneMemberAdded.h"
#include "Server/WorldSession.h"

using namespace AscEmu::Packets;

namespace
{
    constexpr uint32_t UPDATE_INTERVAL = 1000;
    constexpr uint32_t NOTICE_INTERVAL = 5 * 60 * 1000;
    constexpr uint32_t OFFLINE_LIMIT = 30 * 60 * 1000;

    enum Role : uint8_t
    {
        ROLE_TANK   = 0,
        ROLE_HEALER = 1,
        ROLE_DAMAGE = 2,
        ROLE_COUNT  = 3
    };

    // places a party of five has for each role
    constexpr std::array<uint8_t, ROLE_COUNT> ROLE_PLACES = { 1, 1, 3 };

    bool canTakeRole(uint8_t playerClass, uint8_t role)
    {
        switch (role)
        {
            case ROLE_TANK:
                return playerClass == WARRIOR || playerClass == PALADIN || playerClass == DRUID;
            case ROLE_HEALER:
                return playerClass == PRIEST || playerClass == PALADIN || playerClass == SHAMAN || playerClass == DRUID;
            default:
                return true;
        }
    }

    template <typename TMembers>
    uint32_t fillRoles(TMembers const& members, size_t index, std::array<uint8_t, ROLE_COUNT> places)
    {
        if (index == members.size())
            return 0;

        // this member gets no place
        uint32_t best = fillRoles(members, index + 1, places);

        for (uint8_t role = 0; role < ROLE_COUNT; ++role)
        {
            if (places[role] == 0 || !canTakeRole(members[index].playerClass, role))
                continue;

            auto remaining = places;
            --remaining[role];
            best = std::max(best, 1 + fillRoles(members, index + 1, remaining));
        }

        return best;
    }

    void sendStatusTo(uint32_t playerGuid, uint32_t areaId, MeetingStoneAreaStatus status)
    {
        if (auto* const player = sObjectMgr.getPlayer(playerGuid))
            player->sendMeetingStoneSetQueuePacket(areaId, static_cast<uint8_t>(status));
    }

    template <typename TActions>
    void run(TActions const& actions)
    {
        for (auto const& action : actions)
            action();
    }
}

MeetingStoneGroupQueue& MeetingStoneGroupQueue::getInstance()
{
    static MeetingStoneGroupQueue mInstance;
    return mInstance;
}

void MeetingStoneGroupQueue::finalize()
{
    std::lock_guard lock(m_mutex);
    m_players.clear();
    m_groups.clear();
}

//////////////////////////////////////////////////////////////////////////////////////////
// Group data and roles

MeetingStoneGroupQueue::Roster MeetingStoneGroupQueue::readRoster(Group& group)
{
    std::lock_guard lock(group.getLock());

    Roster roster;
    roster.usable = !group.isRaidGroup() && !group.isBGGroup();
    if (auto const* leader = group.GetLeader())
        roster.leaderGuid = leader->guid;

    for (uint32_t i = 0; i < group.GetSubGroupCount(); ++i)
        for (auto const* info : group.GetSubGroup(i)->getGroupMembers())
            roster.members.push_back({ info->guid, info->cl });

    return roster;
}

std::optional<MeetingStoneGroupQueue::Roster> MeetingStoneGroupQueue::readRoster(uint32_t groupId)
{
    auto* const group = sObjectMgr.getGroupById(groupId);
    if (group == nullptr)
        return std::nullopt;

    return readRoster(*group);
}

uint32_t MeetingStoneGroupQueue::countFilledRoles(std::vector<Member> const& members)
{
    return fillRoles(members, 0, ROLE_PLACES);
}

bool MeetingStoneGroupQueue::isUsefulFor(std::vector<Member> const& members, Member const& candidate)
{
    if (members.size() >= MAX_GROUP_SIZE_PARTY)
        return false;

    auto extended = members;
    extended.push_back(candidate);
    return countFilledRoles(extended) > countFilledRoles(members);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Messages, sent by the caller after the lock is released

void MeetingStoneGroupQueue::queueStatus(Actions& actions, std::vector<Member> const& members, uint32_t areaId, MeetingStoneAreaStatus status)
{
    for (auto const& member : members)
        actions.emplace_back([guid = member.guid, areaId, status] { sendStatusTo(guid, areaId, status); });
}

void MeetingStoneGroupQueue::queueComplete(Actions& actions, std::vector<Member> const& members)
{
    for (auto const& member : members)
    {
        actions.emplace_back([guid = member.guid]
        {
            if (auto* const player = sObjectMgr.getPlayer(guid))
            {
                SmsgMeetingstoneComplete managedPacket;
                player->getSession()->sendManagedPacket(managedPacket);
            }
        });
    }

    queueStatus(actions, members, 0, MeetingStoneAreaStatus::None);
}

void MeetingStoneGroupQueue::queueInProgress(Actions& actions, std::vector<Member> const& members)
{
    for (auto const& member : members)
    {
        actions.emplace_back([guid = member.guid]
        {
            if (auto* const player = sObjectMgr.getPlayer(guid))
            {
                SmsgMeetingstoneInProgress managedPacket;
                player->getSession()->sendManagedPacket(managedPacket);
            }
        });
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Requests of players

void MeetingStoneGroupQueue::join(Player& player, uint32_t areaId)
{
    Entry entry;
    entry.areaId = areaId;
    entry.team = player.getTeam();
    entry.leaderGuid = player.getGuidLow();
    entry.noticeTimer = NOTICE_INTERVAL;

    uint32_t groupId = 0;
    if (auto* const group = player.getGroup())
    {
        groupId = group->GetID();
        entry.members = readRoster(*group).members;
    }
    else
    {
        entry.members.push_back({ player.getGuidLow(), player.getClass() });
    }

    Actions actions;
    queueStatus(actions, entry.members, areaId, MeetingStoneAreaStatus::JoinedQueue);

    {
        std::lock_guard lock(m_mutex);
        entry.ticket = m_nextTicket++;

        m_players.erase(player.getGuidLow());
        if (groupId != 0)
            m_groups.insert_or_assign(groupId, std::move(entry));
        else
            m_players.insert_or_assign(player.getGuidLow(), std::move(entry));
    }

    run(actions);
}

void MeetingStoneGroupQueue::leave(Player& player)
{
    auto* const group = player.getGroup();
    const uint32_t groupId = group != nullptr ? group->GetID() : 0;

    Actions actions;
    {
        std::lock_guard lock(m_mutex);

        if (groupId != 0)
        {
            const auto itr = m_groups.find(groupId);
            if (itr != m_groups.end() && itr->second.leaderGuid == player.getGuidLow())
            {
                queueStatus(actions, itr->second.members, 0, MeetingStoneAreaStatus::LeftQueue);
                m_groups.erase(itr);
            }
        }
        else if (m_players.erase(player.getGuidLow()) != 0)
        {
            actions.emplace_back([guid = player.getGuidLow()] { sendStatusTo(guid, 0, MeetingStoneAreaStatus::LeftQueue); });
        }
    }

    // only the leader takes a party out, everybody else is told that there is nothing to leave
    if (actions.empty())
        player.sendMeetingStoneSetQueuePacket(0, static_cast<uint8_t>(MeetingStoneAreaStatus::None));

    run(actions);
}

void MeetingStoneGroupQueue::sendStatus(Player& player)
{
    auto* const group = player.getGroup();
    const uint32_t groupId = group != nullptr ? group->GetID() : 0;

    uint32_t areaId = 0;
    auto status = MeetingStoneAreaStatus::None;
    {
        std::lock_guard lock(m_mutex);

        if (groupId != 0)
        {
            m_players.erase(player.getGuidLow());

            if (const auto itr = m_groups.find(groupId); itr != m_groups.end())
            {
                areaId = itr->second.areaId;
                status = MeetingStoneAreaStatus::JoinedQueue;
            }
        }
        else if (const auto itr = m_players.find(player.getGuidLow()); itr != m_players.end())
        {
            itr->second.offline = false;
            itr->second.offlineTime = 0;
            areaId = itr->second.areaId;
            status = MeetingStoneAreaStatus::JoinedQueue;
        }
    }

    player.sendMeetingStoneSetQueuePacket(areaId, static_cast<uint8_t>(status));
}

//////////////////////////////////////////////////////////////////////////////////////////
// Events

void MeetingStoneGroupQueue::onLogout(uint32_t playerGuid)
{
    std::lock_guard lock(m_mutex);

    if (const auto itr = m_players.find(playerGuid); itr != m_players.end())
    {
        itr->second.offline = true;
        itr->second.offlineTime = 0;
    }
}

void MeetingStoneGroupQueue::onMemberRemoved(uint32_t groupId, uint32_t playerGuid, bool wasLeader, bool wasKicked)
{
    Actions actions;
    {
        std::lock_guard lock(m_mutex);

        const auto itr = m_groups.find(groupId);
        if (itr == m_groups.end())
            return;

        auto& entry = itr->second;
        const auto memberItr = std::find_if(entry.members.begin(), entry.members.end(), [playerGuid](Member const& member) { return member.guid == playerGuid; });
        if (memberItr == entry.members.end())
            return;

        const Member removed = *memberItr;
        entry.members.erase(memberItr);

        if (wasKicked)
        {
            // the party is out of the queue, the removed player goes on waiting alone
            Entry single;
            single.areaId = entry.areaId;
            single.team = entry.team;
            single.leaderGuid = playerGuid;
            single.ticket = m_nextTicket++;
            single.members.push_back(removed);

            queueStatus(actions, entry.members, 0, MeetingStoneAreaStatus::MemberRemoved);
            queueStatus(actions, single.members, single.areaId, MeetingStoneAreaStatus::LookingForNewParty);

            m_players.insert_or_assign(playerGuid, std::move(single));
            m_groups.erase(itr);
        }
        else
        {
            queueStatus(actions, { removed }, 0, MeetingStoneAreaStatus::None);

            if (wasLeader)
            {
                queueStatus(actions, entry.members, 0, MeetingStoneAreaStatus::LeftQueue);
                m_groups.erase(itr);
            }
            else
            {
                queueStatus(actions, entry.members, entry.areaId, MeetingStoneAreaStatus::MemberLeft);
            }
        }
    }

    run(actions);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Update, called by the world thread

void MeetingStoneGroupQueue::update(uint32_t diff)
{
    m_updateTimer += diff;
    if (m_updateTimer < UPDATE_INTERVAL)
        return;

    const uint32_t elapsed = m_updateTimer;
    m_updateTimer = 0;

    Actions actions;
    refreshEntries(elapsed, actions);
    run(actions);

    for (auto const& match : findMatches())
        executeMatch(match);
}

void MeetingStoneGroupQueue::refreshEntries(uint32_t diff, Actions& actions)
{
    std::vector<uint32_t> groupIds;
    std::vector<uint32_t> playerGuids;
    {
        std::lock_guard lock(m_mutex);
        for (auto const& [groupId, _] : m_groups)
            groupIds.push_back(groupId);
        for (auto const& [guid, entry] : m_players)
            if (!entry.offline)
                playerGuids.push_back(guid);
    }

    std::map<uint32_t, std::optional<Roster>> rosters;
    for (const auto groupId : groupIds)
        rosters.emplace(groupId, readRoster(groupId));

    std::map<uint32_t, uint32_t> groupOfPlayer;
    std::set<uint32_t> goneOffline;
    for (const auto guid : playerGuids)
    {
        auto* const player = sObjectMgr.getPlayer(guid);
        if (player == nullptr)
            goneOffline.insert(guid);
        else if (auto* const group = player->getGroup())
            groupOfPlayer.emplace(guid, group->GetID());
    }

    std::lock_guard lock(m_mutex);

    for (auto const& [groupId, roster] : rosters)
    {
        const auto itr = m_groups.find(groupId);
        if (itr == m_groups.end())
            continue;

        auto& entry = itr->second;
        if (!roster.has_value() || roster->members.empty())
        {
            queueStatus(actions, entry.members, 0, MeetingStoneAreaStatus::None);
            m_groups.erase(itr);
            continue;
        }

        if (!roster->usable || roster->leaderGuid != entry.leaderGuid)
        {
            queueStatus(actions, roster->members, 0, MeetingStoneAreaStatus::LeftQueue);
            m_groups.erase(itr);
            continue;
        }

        entry.members = roster->members;
        if (entry.members.size() >= MAX_GROUP_SIZE_PARTY)
        {
            queueComplete(actions, entry.members);
            m_groups.erase(itr);
            continue;
        }

        if (entry.noticeTimer <= diff)
        {
            entry.noticeTimer = NOTICE_INTERVAL;
            queueInProgress(actions, entry.members);
        }
        else
        {
            entry.noticeTimer -= diff;
        }
    }

    for (auto itr = m_players.begin(); itr != m_players.end();)
    {
        auto& entry = itr->second;

        // joined a party in another way
        if (const auto groupItr = groupOfPlayer.find(itr->first); groupItr != groupOfPlayer.end())
        {
            const auto queued = m_groups.find(groupItr->second);
            if (queued != m_groups.end())
                queueStatus(actions, entry.members, queued->second.areaId, MeetingStoneAreaStatus::JoinedQueue);
            else
                queueStatus(actions, entry.members, 0, MeetingStoneAreaStatus::LeftQueue);

            itr = m_players.erase(itr);
            continue;
        }

        if (goneOffline.contains(itr->first))
            entry.offline = true;

        if (entry.offline)
        {
            entry.offlineTime += diff;
            if (entry.offlineTime >= OFFLINE_LIMIT)
            {
                itr = m_players.erase(itr);
                continue;
            }
        }

        ++itr;
    }
}

std::vector<MeetingStoneGroupQueue::Match> MeetingStoneGroupQueue::findMatches()
{
    std::vector<Match> matches;
    std::lock_guard lock(m_mutex);

    const auto sortByTicket = [](auto& entries)
    {
        std::vector<std::pair<uint64_t, uint32_t>> sorted;
        for (auto const& [key, entry] : entries)
            if (!entry.offline)
                sorted.emplace_back(entry.ticket, key);
        std::sort(sorted.begin(), sorted.end());
        return sorted;
    };

    const auto players = sortByTicket(m_players);

    const auto isSuitable = [](Entry const& target, Entry const& candidate)
    {
        return target.areaId == candidate.areaId && target.team == candidate.team && isUsefulFor(target.members, candidate.members.front());
    };

    // parties first, the longest waiting one gets the longest waiting player
    for (auto const& [ticket, groupId] : sortByTicket(m_groups))
    {
        auto& group = m_groups.at(groupId);
        for (auto const& [playerTicket, guid] : players)
        {
            const auto itr = m_players.find(guid);
            if (itr == m_players.end() || !isSuitable(group, itr->second))
                continue;

            matches.push_back({ groupId, group, itr->second });
            group.members.push_back(itr->second.members.front());
            m_players.erase(itr);
        }
    }

    // then two players start a new one
    for (size_t i = 0; i < players.size(); ++i)
    {
        const auto first = m_players.find(players[i].second);
        if (first == m_players.end())
            continue;

        for (size_t j = i + 1; j < players.size(); ++j)
        {
            const auto second = m_players.find(players[j].second);
            if (second == m_players.end() || !isSuitable(first->second, second->second))
                continue;

            matches.push_back({ 0, first->second, second->second });
            m_players.erase(second);
            m_players.erase(first);
            break;
        }
    }

    return matches;
}

void MeetingStoneGroupQueue::putBack(Entry const& entry)
{
    std::lock_guard lock(m_mutex);
    m_players.try_emplace(entry.leaderGuid, entry);
}

void MeetingStoneGroupQueue::executeMatch(Match const& match)
{
    auto* const joiner = sObjectMgr.getPlayer(match.joiner.leaderGuid);
    if (joiner == nullptr || joiner->getGroup() != nullptr)
    {
        // the next update sorts out players who are offline or in a party
        putBack(match.joiner);
        if (match.groupId == 0)
            putBack(match.leader);
        return;
    }

    auto* group = match.groupId != 0 ? sObjectMgr.getGroupById(match.groupId) : nullptr;
    if (match.groupId != 0 && (group == nullptr || group->IsFull()))
    {
        putBack(match.joiner);
        return;
    }

    if (group == nullptr)
    {
        auto* const leader = sObjectMgr.getPlayer(match.leader.leaderGuid);
        if (leader == nullptr || leader->getGroup() != nullptr)
        {
            putBack(match.joiner);
            putBack(match.leader);
            return;
        }

        group = sObjectMgr.createGroup();
        group->AddMember(leader->getPlayerInfo());

        Entry entry = match.leader;
        entry.noticeTimer = NOTICE_INTERVAL;
        entry.members.push_back(match.joiner.members.front());

        std::lock_guard lock(m_mutex);
        m_groups.insert_or_assign(group->GetID(), std::move(entry));
    }

    if (!group->AddMember(joiner->getPlayerInfo()))
    {
        putBack(match.joiner);
        return;
    }

    SmsgMeetingstoneMemberAdded managedPacket(joiner->getGuid());
    PacketBroadcast::sendFromGroup(*group, managedPacket, joiner);

    joiner->sendMeetingStoneSetQueuePacket(match.joiner.areaId, static_cast<uint8_t>(MeetingStoneAreaStatus::JoinedQueue));
}
