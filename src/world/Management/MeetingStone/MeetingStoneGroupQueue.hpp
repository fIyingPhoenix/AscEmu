/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <vector>

class Group;
class Player;

// Status byte of SMSG_MEETINGSTONE_SETQUEUE in 1.x
enum class MeetingStoneAreaStatus : uint8_t
{
    LeftQueue          = 0,
    JoinedQueue        = 1,
    MemberLeft         = 2,
    MemberRemoved      = 3,
    LookingForNewParty = 4,
    None               = 5
};

// The queue of the meeting stones in 1.x: a player or a whole party waits for the dungeon area of
// the stone. Parties are filled up to five members, two waiting players start a new party.
//
// Players of all maps use it. The lock only covers the lists; packets are sent and groups are
// changed after it has been released.
class MeetingStoneGroupQueue
{
    MeetingStoneGroupQueue() = default;
    ~MeetingStoneGroupQueue() = default;

public:
    static MeetingStoneGroupQueue& getInstance();

    MeetingStoneGroupQueue(MeetingStoneGroupQueue&&) = delete;
    MeetingStoneGroupQueue(MeetingStoneGroupQueue const&) = delete;
    MeetingStoneGroupQueue& operator=(MeetingStoneGroupQueue&&) = delete;
    MeetingStoneGroupQueue& operator=(MeetingStoneGroupQueue const&) = delete;

    void finalize();
    void update(uint32_t diff);

    void join(Player& player, uint32_t areaId);
    void leave(Player& player);

    // Answers with the state of the player, a player who was waiting before logging out waits again
    void sendStatus(Player& player);

    void onLogout(uint32_t playerGuid);
    void onMemberRemoved(uint32_t groupId, uint32_t playerGuid, bool wasLeader, bool wasKicked);

private:
    struct Member
    {
        uint32_t guid = 0;
        uint8_t playerClass = 0;
    };

    struct Entry
    {
        uint32_t areaId = 0;
        uint32_t team = 0;
        uint32_t leaderGuid = 0;
        uint64_t ticket = 0;            // lower = waiting for longer
        uint32_t noticeTimer = 0;
        uint32_t offlineTime = 0;
        bool offline = false;
        std::vector<Member> members;
    };

    struct Roster
    {
        uint32_t leaderGuid = 0;
        bool usable = false;            // a party, not a raid or battleground group
        std::vector<Member> members;
    };

    struct Match
    {
        uint32_t groupId = 0;           // 0 = the two players start a new party
        Entry leader;
        Entry joiner;
    };

    using Actions = std::vector<std::function<void()>>;

    static std::optional<Roster> readRoster(uint32_t groupId);
    static Roster readRoster(Group& group);

    static uint32_t countFilledRoles(std::vector<Member> const& members);
    static bool isUsefulFor(std::vector<Member> const& members, Member const& candidate);

    static void queueStatus(Actions& actions, std::vector<Member> const& members, uint32_t areaId, MeetingStoneAreaStatus status);
    static void queueComplete(Actions& actions, std::vector<Member> const& members);
    static void queueInProgress(Actions& actions, std::vector<Member> const& members);

    void refreshEntries(uint32_t diff, Actions& actions);
    std::vector<Match> findMatches();
    void executeMatch(Match const& match);
    void putBack(Entry const& entry);

    std::mutex m_mutex;
    std::map<uint32_t, Entry> m_players;    // by player guid
    std::map<uint32_t, Entry> m_groups;     // by group id
    uint64_t m_nextTicket = 1;
    uint32_t m_updateTimer = 0;
};

#define sMeetingStoneGroupQueue MeetingStoneGroupQueue::getInstance()
