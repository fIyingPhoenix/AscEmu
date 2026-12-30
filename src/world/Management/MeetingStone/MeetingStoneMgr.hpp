/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Objects/Units/Players/PlayerDefines.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

// "Looking For Group" of 2.x. A player searches as "looking for group" (up to three slots) or, as the
// leader of a party, as "looking for more". With auto join and auto fill the server matches the two.
// The queue of the meeting stones in 1.x is in MeetingStoneGroupQueue.hpp, the dungeon finder of 3.x
// and later in LFG/LFGMgr.hpp.
//
// Players of all maps use it. The lock only covers the list; packets are sent and groups are changed
// after it has been released.
static constexpr uint8_t MEETINGSTONE_MAX_LFG_SLOTS = 3;

enum class MeetingStoneLfgType : uint16_t
{
    None           = 0,
    Dungeon        = 1,
    Raid           = 2,
    Quest          = 3,
    Zone           = 4,
    HeroicDungeon  = 5
};

// Mirrors real client's SMSG_MEETINGSTONE_SETQUEUE status byte
enum class MeetingStoneQueueStatus : uint8_t
{
    LeftQueue        = 0,
    InQueue          = 1,
    Unknown          = 2,
    OtherMemberLeft  = 3,
    KickedFromQueue  = 4,
    JoinedGroup      = 5
};

struct MeetingStoneSlot
{
    uint16_t entry = 0;
    uint16_t type = 0;

    [[nodiscard]] bool empty() const { return entry == 0 || type == 0; }
    void clear() { entry = 0; }
    bool set(uint16_t _entry, uint16_t _type) { entry = _entry; type = _type; return !empty(); }
    [[nodiscard]] bool is(uint16_t _entry, uint16_t _type) const { return entry == _entry && type == _type; }

    [[nodiscard]] bool isAuto() const
    {
        return entry != 0 && (type == static_cast<uint16_t>(MeetingStoneLfgType::Dungeon) || type == static_cast<uint16_t>(MeetingStoneLfgType::HeroicDungeon));
    }
};

struct MeetingStoneGroupMember
{
    uint64_t guid = 0;
    uint32_t level = 0;
};

// One entry per queued player, keyed by that player's own guid (a solo LFG player is its own
// "leader" entry until matched into a real group, exactly like the reference implementation).
struct MeetingStonePlayerInfo
{
    void clear()
    {
        more.clear();
        for (auto& slot : group)
            slot.clear();
    }

    [[nodiscard]] bool isAutoFill() const { return more.isAuto(); }

    [[nodiscard]] bool isAutoJoin() const
    {
        for (auto const& slot : group)
            if (slot.isAuto())
                return true;
        return false;
    }

    [[nodiscard]] bool isEmpty() const { return !isLFM() && !isLFG(); }

    [[nodiscard]] bool isLFG() const
    {
        for (auto const& slot : group)
            if (!slot.empty())
                return true;
        return false;
    }

    [[nodiscard]] bool isLFG(uint16_t entry, uint16_t type, bool autoOnly) const
    {
        for (auto const& slot : group)
            if (slot.is(entry, type) && (!autoOnly || slot.isAuto()))
                return true;
        return false;
    }

    [[nodiscard]] bool isLFG(MeetingStonePlayerInfo const& other, bool autoOnly) const { return isLFG(other.more.entry, other.more.type, autoOnly); }
    [[nodiscard]] bool isLFM() const { return !more.empty(); }
    [[nodiscard]] bool isLFM(uint16_t entry, uint16_t type) const { return more.is(entry, type); }

    MeetingStoneSlot group[MEETINGSTONE_MAX_LFG_SLOTS];
    MeetingStoneSlot more;
    std::string comment;
    PlayerTeam team = TEAM_ALLIANCE;
    uint32_t level = 0;
    uint32_t zoneId = 0;
    bool status = false;
    uint64_t leaderGuid = 0;

    bool autoFill = false;
    bool autoJoin = false;

    bool pendingTransfer = false;
    uint64_t pendingLeaderGuid = 0;
    uint32_t pendingEntry = 0;
    std::set<uint64_t> declinedLeaders;     // not offered again in this search

    std::vector<MeetingStoneGroupMember> members;
    std::vector<uint64_t> pendingMembers;
};

class MeetingStoneQueue
{
    MeetingStoneQueue() = default;
    ~MeetingStoneQueue() = default;

public:
    static MeetingStoneQueue& getInstance();
    void initialize();
    void finalize();

    MeetingStoneQueue(MeetingStoneQueue&&) = delete;
    MeetingStoneQueue(MeetingStoneQueue const&) = delete;
    MeetingStoneQueue& operator=(MeetingStoneQueue&&) = delete;
    MeetingStoneQueue& operator=(MeetingStoneQueue const&) = delete;

    // keeps the entries equal to the real groups, called by the world thread
    void update(uint32_t diff);
    void removePlayer(uint64_t playerGuid);

    void setComment(uint64_t playerGuid, std::string const& comment);
    void setAutoFill(uint64_t playerGuid, bool state);
    void setAutoJoin(uint64_t playerGuid, bool state);

    void setLookingForMore(MeetingStonePlayerInfo info, uint64_t invokerGuid);
    void stopLookingForMore(uint64_t playerGuid);

    void setLookingForGroup(MeetingStonePlayerInfo info, uint8_t slot, uint64_t invokerGuid);
    void stopLookingForGroup(uint64_t leaderGuid);

    void acceptPendingJoin(uint64_t playerGuid);
    void declinePendingJoin(uint64_t playerGuid);

    void sendListQueryResponse(uint64_t playerGuid, PlayerTeam playerTeam, uint32_t type, uint32_t entry);

private:
    using Actions = std::vector<std::function<void()>>;
    using Queue = std::map<uint64_t, MeetingStonePlayerInfo>;

    // The functions below need the lock and only collect what has to be sent
    void tryJoin(uint64_t playerGuid, bool isFirstTry, Actions& actions);
    void tryFill(uint64_t leaderGuid, bool isFirstTry, Actions& actions);
    bool offerMember(MeetingStonePlayerInfo& leaderInfo, MeetingStonePlayerInfo& joinerInfo, Actions& actions);
    void clearPendingJoin(MeetingStonePlayerInfo& joinerInfo);
    Queue::iterator eraseEntry(Queue::iterator itr, bool completed, Actions& actions);

    void queueUpdate(uint64_t leaderGuid, uint64_t playerGuid, Actions& actions) const;
    void queueUpdateForAll(uint64_t leaderGuid, Actions& actions) const;
    void updateQueueStatus(uint64_t leaderGuid, Actions& actions);

    std::mutex m_mutex;
    uint32_t m_updateTimer = 0;
    std::map<uint64_t, MeetingStonePlayerInfo> m_queuedPlayers;
};

#define sMeetingStoneQueue MeetingStoneQueue::getInstance()
