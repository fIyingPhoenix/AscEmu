/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotDungeonFinder.hpp"
#include "BotCombat.hpp"
#include "BotMemory.hpp"
#include "BotMgr.hpp"

#include "Logging/Log.hpp"
#include "Management/Group.h"
#include "Management/LFG/LFGMgr.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Server/ClientProtocol.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/MySQLStructures.h"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Random.hpp"
#include "WoWGuid.hpp"

#include <algorithm>
#include <string>
#include <vector>

using namespace Bots;

namespace
{
    // a seat nobody has shown a sign of life for is free again (the bot logged out)
    constexpr uint32_t SeatTimeoutSeconds = 90;

    // Bots that wait for the same random dungeon on the same side, at most. More would only
    // make the queue long: a group needs one tank, one healer and three others.
    constexpr uint32_t MaxTanksWaiting = 2;
    constexpr uint32_t MaxHealersWaiting = 2;
    constexpr uint32_t MaxDamageWaiting = 6;

    constexpr uint32_t AnswerWaitLimit = 150000;    // ms: the offer of the finder ends after two minutes
    constexpr uint32_t EnterLimit = 60000;          // ms to get into the dungeon
    constexpr uint32_t EnterRetry = 20000;          // ms after which the bot asks to be taken in again
    constexpr uint32_t GatherTime = 10000;          // ms the one who goes first waits at the entrance
    constexpr uint32_t LootTime = 20000;            // ms in the dungeon after the last boss
    constexpr uint32_t IdleLimit = 300000;          // ms without a fight after which a bot leaves
    constexpr uint32_t ExitRetry = 15000;           // ms after which the way out is asked for again

    struct FinderDungeon
    {
        uint32_t id;
        uint32_t minLevel;
        uint32_t maxLevel;
        uint32_t mapId;
    };

    // The dungeons the bots queue for: by name, not at random. A random one can be any
    // dungeon of its list, and the bots only go where their parties go too: where a group
    // with their equipment can fight, see BotWorld.
    std::vector<FinderDungeon> const& finderDungeons()
    {
        // read by the first bot that asks, the stores and the world of the bots are loaded long before
        static const std::vector<FinderDungeon> s_list = []()
        {
            std::vector<FinderDungeon> list;
            for (uint32_t i = 0; i < sLFGDungeonStore.getNumRows(); ++i)
            {
                WDB::Structures::LFGDungeonEntry const* dungeon = sLFGDungeonStore.lookupEntry(i);

                // a group of the finder enters on normal difficulty: no heroic ones
                if (dungeon != nullptr && dungeon->type == LFG_TYPE_DUNGEON && dungeon->difficulty == 0 && dungeon->map > 0
                    && BotMgr::isDungeonForBots(static_cast<uint32_t>(dungeon->map)))
                    list.push_back({ dungeon->ID, dungeon->minlevel, dungeon->maxlevel, static_cast<uint32_t>(dungeon->map) });
            }
            return list;
        }();

        return s_list;
    }

    /// The dungeons for this level, all of them: the finder puts bots together that have one
    /// in common, and bots of a few levels apart have. Returns one of them, 0: there is none.
    ///
    /// A dungeon that the groups of the bots gave up again and again is left out, see
    /// BotMemory.hpp: every bot leaves out the same ones, so they still have the others in
    /// common. Not when nothing else is there for the level, and not for a bot that explores.
    uint32_t pickDungeons(uint32_t level, LfgDungeonSet& dungeons)
    {
        const bool usesMemory = sBotMemory.isEnabled() && !sBotMemory.explores();

        uint32_t first = 0;
        for (FinderDungeon const& dungeon : finderDungeons())
        {
            if (dungeon.minLevel > level || level > dungeon.maxLevel)
                continue;

            if (usesMemory && sBotMemory.isBadDungeon(dungeon.mapId, 0))
                continue;

            dungeons.insert(dungeon.id);
            if (first == 0)
                first = dungeon.id;
        }

        if (first != 0 || !usesMemory)
            return first;

        // the memory has left nothing: all of them, as without it
        for (FinderDungeon const& dungeon : finderDungeons())
        {
            if (dungeon.minLevel > level || level > dungeon.maxLevel)
                continue;

            dungeons.insert(dungeon.id);
            if (first == 0)
                first = dungeon.id;
        }

        return first;
    }

    bool onContinent(Player& bot)
    {
        WorldMap* map = bot.getWorldMap();
        return map != nullptr && map->getBaseMap() != nullptr && map->getBaseMap()->isWorldMap();
    }

    bool isFinderGroup(Group* group)
    {
        return group != nullptr && group->isLFGGroup();
    }

    /// what a bot reads from its group of the finder
    struct GroupView
    {
        uint32_t follow = 0;        // low guid of the member that goes first
        uint64_t tank = 0;          // guid of the tank, 0: none or the bot itself
        uint64_t escort = 0;        // guid of the player that goes first, 0: a bot does
        bool isLowestBot = false;   // the bot has the lowest guid of the bots in the group
    };

    /// Every member comes to the same result on its own. The members can be on any map,
    /// only their session, their role and their guid are read.
    GroupView readGroup(Player& bot, Group& group, uint8_t ownRoles, std::vector<uint64_t>* partyGuids, std::vector<uint64_t>* healerGuids)
    {
        thread_local std::vector<CachedCharacterInfo*> s_infos;
        s_infos.clear();

        uint32_t leaderGuid = 0;

        group.Lock();
        for (uint32_t i = 0; i < group.GetSubGroupCount(); ++i)
        {
            if (SubGroup* subGroup = group.GetSubGroup(i))
            {
                for (CachedCharacterInfo* info : subGroup->getGroupMembers())
                    s_infos.push_back(info);
            }
        }

        if (CachedCharacterInfo const* leader = group.GetLeader())
            leaderGuid = leader->guid;
        group.Unlock();

        const auto lower = [](uint32_t& slot, uint32_t value)
        {
            if (slot == 0 || value < slot)
                slot = value;
        };

        const uint32_t ownGuid = bot.getGuidLow();
        uint32_t playerTank = 0;
        uint32_t botTank = 0;
        uint32_t lowestBot = 0;
        uint32_t tankLow = 0;
        uint64_t tankGuid = 0;
        uint64_t playerTankGuid = 0;
        uint64_t playerLeaderGuid = 0;
        bool isLeaderPlayer = false;

        for (CachedCharacterInfo const* info : s_infos)
        {
            if (info == nullptr)
                continue;

            const bool isSelf = info->guid == ownGuid;
            Player* member = isSelf ? &bot : sObjectMgr.getPlayer(info->guid);
            if (member == nullptr)
                continue;

            WorldSession* session = member->getSession();
            const bool isBot = isSelf || (session != nullptr && session->isBot());
            const uint8_t memberRoles = isSelf ? ownRoles : member->retRoles();
            const bool isTank = (memberRoles & ROLE_TANK) != 0;

            if (isBot)
            {
                lower(lowestBot, info->guid);
                if (isTank)
                    lower(botTank, info->guid);
            }
            else
            {
                if (isTank && (playerTank == 0 || info->guid < playerTank))
                {
                    playerTank = info->guid;
                    playerTankGuid = member->getGuid();
                }

                if (info->guid == leaderGuid)
                {
                    isLeaderPlayer = true;
                    playerLeaderGuid = member->getGuid();
                }
            }

            if (isTank && (tankLow == 0 || info->guid < tankLow))
            {
                tankLow = info->guid;
                tankGuid = member->getGuid();
            }

            if (partyGuids != nullptr && !isSelf && member->IsInWorld())
                partyGuids->push_back(member->getGuid());

            if (healerGuids != nullptr && !isSelf && !isTank && (memberRoles & ROLE_HEALER) != 0 && member->IsInWorld())
                healerGuids->push_back(member->getGuid());
        }

        GroupView view;

        // a player who tanks or leads is followed, otherwise the tank of the bots goes first
        if (playerTank != 0)
            view.follow = playerTank;
        else if (isLeaderPlayer)
            view.follow = leaderGuid;
        else if (botTank != 0)
            view.follow = botTank;
        else if (lowestBot != 0)
            view.follow = lowestBot;
        else
            view.follow = ownGuid;

        if (playerTank != 0)
            view.escort = playerTankGuid;
        else if (isLeaderPlayer)
            view.escort = playerLeaderGuid;

        view.tank = tankLow == ownGuid ? 0 : tankGuid;
        view.isLowestBot = lowestBot == ownGuid;
        return view;
    }

    uint8_t rolesOf(Player const& bot, BotState const& state)
    {
        // the role the finder gave with the group, before that the role the bot asked for
        const uint8_t given = bot.retRoles();
        return (given & (ROLE_TANK | ROLE_HEALER | ROLE_DAMAGE)) != 0 ? given : state.finderRoles;
    }
}

BotDungeonFinder& BotDungeonFinder::getInstance()
{
    static BotDungeonFinder mInstance;
    return mInstance;
}

bool BotDungeonFinder::isUsable() const
{
    // queue, proposal and teleport of the finder are written for the dungeon data of 3.x
    return worldConfig.bots.finderEnabled && worldConfig.bots.finderQueuePercent != 0 && worldConfig.bots.finderMaxGroups != 0
        && WoW::isServerExpansionAtLeast(WoW::Expansion::_WotLK) && !WoW::isServerExpansionAtLeast(WoW::Expansion::_Cata);
}

bool BotDungeonFinder::isChosen(uint32_t guidLow) const
{
    // the same bots for two hours, then others
    const uint32_t epoch = static_cast<uint32_t>(UNIXTIME / 7200);

    uint32_t hash = guidLow * 2654435761u + epoch * 40503u;
    hash ^= hash >> 15;
    hash *= 2246822519u;
    hash ^= hash >> 13;

    return hash % 100 < worldConfig.bots.finderQueuePercent;
}

bool BotDungeonFinder::isInside(BotState const& state)
{
    return state.finderStage == static_cast<uint8_t>(FinderStage::Inside);
}

FinderTotals BotDungeonFinder::getTotals() const
{
    FinderTotals totals;
    totals.joins = m_joins.load(std::memory_order_relaxed);
    totals.groups = m_groups.load(std::memory_order_relaxed);
    totals.dungeons = m_dungeons.load(std::memory_order_relaxed);
    totals.cleared = m_cleared.load(std::memory_order_relaxed);
    totals.accepted = m_accepted.load(std::memory_order_relaxed);
    totals.grouped = m_grouped.load(std::memory_order_relaxed);
    totals.entered = m_entered.load(std::memory_order_relaxed);
    totals.notTakenIn = m_notTakenIn.load(std::memory_order_relaxed);
    totals.leftTime = m_leftTime.load(std::memory_order_relaxed);
    totals.leftIdle = m_leftIdle.load(std::memory_order_relaxed);
    totals.leftGroup = m_leftGroup.load(std::memory_order_relaxed);

    {
        std::lock_guard<std::mutex> guard(m_seatMutex);
        for (const auto& [guidLow, seat] : m_seats)
        {
            if (!seat.inside)
                ++totals.queued;
        }
    }
    return totals;
}

//////////////////////////////////////////////////////////////////////////////////////////
// The seats: who waits for which dungeon in which role

uint8_t BotDungeonFinder::takeSeat(uint32_t guidLow, uint32_t key, bool canTank, bool canHeal)
{
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::mutex> guard(m_seatMutex);

    uint32_t tanks = 0;
    uint32_t healers = 0;
    uint32_t damage = 0;
    uint32_t all = 0;

    for (auto itr = m_seats.begin(); itr != m_seats.end();)
    {
        Seat const& seat = itr->second;
        if (seat.seen + SeatTimeoutSeconds < now || itr->first == guidLow)
        {
            itr = m_seats.erase(itr);
            continue;
        }

        ++all;

        if (!seat.inside && seat.key == key)
        {
            if ((seat.role & ROLE_TANK) != 0)
                ++tanks;
            else if ((seat.role & ROLE_HEALER) != 0)
                ++healers;
            else
                ++damage;
        }

        ++itr;
    }

    // every group is an instance with its own thread
    if (all >= worldConfig.bots.finderMaxGroups * 5)
        return 0;

    const bool tankFree = canTank && tanks < MaxTanksWaiting;
    const bool healerFree = canHeal && healers < MaxHealersWaiting;
    const bool damageFree = damage < MaxDamageWaiting;

    // What the queue is short of first. A class that can tank or heal does so only some of
    // the time when nothing is missing, as players of these classes do.
    uint8_t role = 0;
    if (tankFree && tanks * 3 <= damage)
        role = ROLE_TANK;
    else if (healerFree && healers * 3 <= damage)
        role = ROLE_HEALER;
    else if (tankFree && Util::getRandomUInt(99) < 30)
        role = ROLE_TANK;
    else if (healerFree && Util::getRandomUInt(99) < 40)
        role = ROLE_HEALER;
    else if (damageFree)
        role = ROLE_DAMAGE;
    else if (tankFree)
        role = ROLE_TANK;
    else if (healerFree)
        role = ROLE_HEALER;

    if (role == 0)
        return 0;

    Seat& seat = m_seats[guidLow];
    seat.key = key;
    seat.role = role;
    seat.inside = false;
    seat.seen = now;
    return role;
}

void BotDungeonFinder::touchSeat(uint32_t guidLow, bool inside)
{
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::mutex> guard(m_seatMutex);
    Seat& seat = m_seats[guidLow];
    seat.inside = inside;
    seat.seen = now;
}

void BotDungeonFinder::dropSeat(uint32_t guidLow)
{
    std::lock_guard<std::mutex> guard(m_seatMutex);
    m_seats.erase(guidLow);
}

bool BotDungeonFinder::isBusy(uint32_t guidLow) const
{
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::mutex> guard(m_seatMutex);
    const auto itr = m_seats.find(guidLow);
    return itr != m_seats.end() && itr->second.seen + SeatTimeoutSeconds >= now;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Any thread: the offer of a group

void BotDungeonFinder::onProposal(BotState& state, uint32_t proposalId, LfgProposal const& proposal) const
{
    if (proposal.state == LFG_PROPOSAL_FAILED)
    {
        // somebody declined or did not answer: the bot is back in the queue or out of it
        uint32_t expected = proposalId;
        state.finderProposal.compare_exchange_strong(expected, 0);
        return;
    }

    // an answer of another member comes with the same offer again
    if (proposal.state != LFG_PROPOSAL_INITIATING || state.finderProposal.load() == proposalId)
        return;

    bool hasPlayers = false;
    for (const auto& member : proposal.players)
    {
        WoWGuid memberGuid;
        memberGuid.init(member.first);

        Player* player = sObjectMgr.getPlayer(memberGuid.getCounter());
        if (player != nullptr && player->getSession() != nullptr && !player->getSession()->isBot())
        {
            hasPlayers = true;
            break;
        }
    }

    state.finderWithPlayers.store(hasPlayers);
    state.finderProposal.store(proposalId);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread: what a bot does with the finder

bool BotDungeonFinder::step(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (state.finderLeaving)
        return stepLeaving(bot, state, thinkTime);

    const FinderStage stage = static_cast<FinderStage>(state.finderStage);
    if (stage != FinderStage::None)
    {
        state.finderTime += thinkTime;

        // the one who goes first gives the others a moment to arrive
        if (stage == FinderStage::Inside && state.finderTime < GatherTime && !bot.isInCombat() && state.plan.leaderGuid == bot.getGuidLow())
            return true;
    }

    // nothing of the finder is looked at in every decision
    if (state.finderTimer > thinkTime)
    {
        state.finderTimer -= thinkTime;
        return false;
    }

    switch (stage)
    {
        case FinderStage::None:
            lookAround(bot, state);
            return state.finderLeaving;

        case FinderStage::Queued:
            stepQueued(bot, state);
            return false;

        case FinderStage::Proposal:
            stepProposal(bot, state);
            return false;

        case FinderStage::Answered:
            stepAnswered(bot, state);
            return false;

        case FinderStage::Entering:
            return stepEntering(bot, state);

        case FinderStage::Inside:
            stepInside(bot, state);
            return state.finderLeaving;
    }

    return false;
}

void BotDungeonFinder::lookAround(Player& bot, BotState& state)
{
    state.finderTimer = 45000 + Util::getRandomUInt(45000);

    Group* group = bot.getGroup();

    // In a group of the finder without a run: the server was stopped or the bot was logged
    // out while it was in a dungeon. Out of the group, and out of the dungeon when the bot
    // still stands in it.
    if (isFinderGroup(group))
    {
        if (state.plan.role != Role::Solo)
            return;

        leaveGroup(bot, *group);
        sLfgMgr.RemovePlayerData(bot.getGuid());

        if (!onContinent(bot))
        {
            state.finderMap = bot.GetMapId();
            state.finderLeaving = true;
            state.finderTime = 0;
            queueExit(bot, state, false);
        }
        return;
    }

    // a bot that hunts alone, has arrived at its place and is free to go
    if (!isUsable() || state.plan.role != Role::Solo || !state.hasHome || state.anchored || group != nullptr)
        return;

    if (bot.isOnTaxi() || bot.GetTransport() != nullptr || !onContinent(bot) || bot.getBattleground() != nullptr || bot.isQueuedForBg() || bot.hasQueuedBgInstanceId())
        return;

    const uint32_t guidLow = bot.getGuidLow();
    if (!isChosen(guidLow))
        return;

    LfgDungeonSet dungeons;
    const uint32_t dungeonId = pickDungeons(bot.getLevel(), dungeons);
    if (dungeonId == 0)
        return;

    // (the roles are kept in balance among the bots of about the same level on one side)
    const uint32_t key = (bot.getLevel() / 5) * 2 + (bot.getTeam() == TEAM_ALLIANCE ? 0 : 1);
    const uint8_t roles = takeSeat(guidLow, key, Bots::canTank(bot.getClass()), Bots::canHeal(bot.getClass()));
    if (roles == 0)
        return;

    const uint64_t guid = bot.getGuid();
    state.finderProposal.store(0);
    state.finderWithPlayers.store(false);

    // What the join button of the client does. The dungeons the bot is too low or too high
    // for are locked first, the finder picks among the others.
    sLfgMgr.InitializeLockedDungeons(&bot);
    sLfgMgr.Join(&bot, roles, dungeons, std::string());

    if (sLfgMgr.GetState(guid) != LFG_STATE_QUEUED)
    {
        // the finder did not take it: no dungeon of this kind for its level, a debuff of the finder
        dropSeat(guidLow);
        sLfgMgr.RemovePlayerData(guid);
        state.finderTimer = 300000 + Util::getRandomUInt(300000);
        return;
    }

    state.finderStage = static_cast<uint8_t>(FinderStage::Queued);
    state.finderTime = 0;
    state.finderIdle = 0;
    state.finderRoles = roles;
    state.finderDungeon = dungeonId;
    state.finderTimer = 2000;
    m_joins.fetch_add(1, std::memory_order_relaxed);
}

void BotDungeonFinder::stepQueued(Player& bot, BotState& state)
{
    touchSeat(bot.getGuidLow(), false);
    state.finderTimer = 2000;

    const uint32_t proposal = state.finderProposal.load();
    if (proposal != 0 && proposal != state.finderAnswered)
    {
        // a group is offered: the bot takes a moment, like somebody who has to look at it first
        state.finderStage = static_cast<uint8_t>(FinderStage::Proposal);
        state.finderAcceptIn = 1000 + Util::getRandomUInt((std::max<uint32_t>(worldConfig.bots.finderAcceptSeconds, 1) - 1) * 1000);
        state.finderTimer = 500;
        return;
    }

    const LfgState lfgState = sLfgMgr.GetState(bot.getGuid());
    if (lfgState != LFG_STATE_QUEUED && lfgState != LFG_STATE_PROPOSAL)
    {
        // the finder has put it out of the queue (an offer it was part of fell through)
        giveUp(bot, state, false);
        return;
    }

    // never in the queue for ever
    if (bot.getGroup() != nullptr || !isUsable() || state.finderTime >= worldConfig.bots.finderMaxQueueMinutes * 60000)
        giveUp(bot, state, false);
}

void BotDungeonFinder::stepProposal(Player& bot, BotState& state)
{
    touchSeat(bot.getGuidLow(), false);
    state.finderTimer = 500;

    const uint32_t proposal = state.finderProposal.load();
    if (proposal == 0 || proposal == state.finderAnswered)
    {
        // somebody else declined in the meantime
        state.finderStage = static_cast<uint8_t>(FinderStage::Queued);
        state.finderTimer = 1000;
        return;
    }

    if (state.finderAcceptIn > 500)
    {
        state.finderAcceptIn -= 500;
        return;
    }

    // the finder cannot take along somebody who flies or rides a ship
    const bool accept = (worldConfig.bots.finderFillPlayerGroups || !state.finderWithPlayers.load())
        && bot.getGroup() == nullptr && !bot.isOnTaxi() && bot.GetTransport() == nullptr;

    state.finderAnswered = proposal;
    state.finderAcceptIn = 0;

    // what the buttons of the offer do. With the last yes the finder makes the group and
    // takes its members into the dungeon.
    sLfgMgr.UpdateProposal(proposal, bot.getGuid(), accept);

    if (!accept)
    {
        giveUp(bot, state, false);
        return;
    }

    m_accepted.fetch_add(1, std::memory_order_relaxed);
    state.finderStage = static_cast<uint8_t>(FinderStage::Answered);
    state.finderIdle = 0;
    state.finderTimer = 1000;
}

void BotDungeonFinder::stepAnswered(Player& bot, BotState& state)
{
    touchSeat(bot.getGuidLow(), false);
    state.finderTimer = 1000;

    Group* group = bot.getGroup();
    if (isFinderGroup(group))
    {
        // everybody said yes: the group is made
        WDB::Structures::LFGDungeonEntry const* dungeon = sLFGDungeonStore.lookupEntry(sLfgMgr.GetDungeon(group->GetID()));
        if (dungeon == nullptr || dungeon->map <= 0)
        {
            giveUp(bot, state, true);
            return;
        }

        state.finderStage = static_cast<uint8_t>(FinderStage::Entering);
        m_grouped.fetch_add(1, std::memory_order_relaxed);
        state.finderGroup = group->GetID();
        state.finderMap = static_cast<uint32_t>(dungeon->map);
        state.finderIdle = 0;
        touchSeat(bot.getGuidLow(), true);

        // one of the bots counts the group
        if (readGroup(bot, *group, rolesOf(bot, state), nullptr, nullptr).isLowestBot)
            m_groups.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    const uint32_t proposal = state.finderProposal.load();
    if (proposal != 0 && proposal != state.finderAnswered)
    {
        // the first offer fell through, here is the next one
        state.finderStage = static_cast<uint8_t>(FinderStage::Proposal);
        state.finderAcceptIn = 1000 + Util::getRandomUInt((std::max<uint32_t>(worldConfig.bots.finderAcceptSeconds, 1) - 1) * 1000);
        state.finderTimer = 500;
        return;
    }

    const LfgState lfgState = sLfgMgr.GetState(bot.getGuid());
    if (proposal == 0 && lfgState == LFG_STATE_QUEUED)
    {
        state.finderStage = static_cast<uint8_t>(FinderStage::Queued);
        return;
    }

    state.finderIdle += 1000;
    if (lfgState == LFG_STATE_NONE || state.finderIdle >= AnswerWaitLimit)
        giveUp(bot, state, false);
}

bool BotDungeonFinder::stepEntering(Player& bot, BotState& state)
{
    touchSeat(bot.getGuidLow(), true);
    state.finderTimer = 1000;

    if (bot.GetMapId() == state.finderMap)
    {
        enterDungeon(bot, state);
        return true;
    }

    if (!isFinderGroup(bot.getGroup()))
    {
        giveUp(bot, state, false);
        return false;
    }

    state.finderIdle += 1000;
    if (state.finderIdle >= EnterLimit)
    {
        m_notTakenIn.fetch_add(1, std::memory_order_relaxed);
        // the dungeon does not take the bot
        giveUp(bot, state, true);
        return false;
    }

    // The finder could not take the bot along (it was dead at that moment): it asks again,
    // like the button of the client. It comes out next to a member that is inside.
    if (state.finderIdle % EnterRetry == 0)
        sLfgMgr.TeleportPlayer(&bot, false);

    return false;
}

void BotDungeonFinder::enterDungeon(Player& bot, BotState& state)
{
    LocationVector entrance = bot.GetPosition();
    if (MySQLStructure::AreaTrigger const* trigger = sMySQLStore.getMapEntranceTrigger(state.finderMap))
        entrance = LocationVector(trigger->x, trigger->y, trigger->z, trigger->o);

    // From here on the bot is a member of a dungeon party for the rest of the code: the party
    // has no door to walk to and no list of members, the group of the finder is its party.
    state.finderPlan = state.plan;
    m_entered.fetch_add(1, std::memory_order_relaxed);

    Plan& plan = state.plan;
    plan.role = Role::Dungeon;
    plan.partyKey = 0;
    plan.leaderGuid = bot.getGuidLow();
    plan.dungeonMap = state.finderMap;
    plan.dungeonEntrance = entrance;
    plan.hasDungeonDoor = false;
    plan.cityPoints.clear();

    state.finderStage = static_cast<uint8_t>(FinderStage::Inside);
    state.finderTime = 0;
    state.finderIdle = 0;
    state.finderFinished = false;
    state.finderTimer = 3000;

    state.hasHome = true;
    state.home = bot.GetPosition();
    state.targetGuid = 0;
    state.lootGuid = 0;
    state.travelling = false;
    state.errand = 0;
    state.dungeonStage = 0;
    state.dungeonTimer = 0;
    state.dungeonTries = 0;
    state.enterTimer = 0;
    state.doorTimer = 0;
    BotMgr::clearDungeonVisit(state);

    // the finder took the bot off its mount, its speed is still the speed of the ride
    if (state.mounted)
    {
        bot.dismount();
        bot.setSpeedRate(TYPE_RUN, bot.getSpeedRate(TYPE_RUN, false), true);
        state.mounted = false;
    }

    if (state.sitting)
    {
        bot.setStandState(STANDSTATE_STAND);
        state.sitting = false;
        state.eating = false;
    }

    applyRoles(bot, state);
    touchSeat(bot.getGuidLow(), true);
}

bool BotDungeonFinder::applyRoles(Player& bot, BotState& state) const
{
    state.partyGuids.clear();
    state.healerGuids.clear();
    state.tankGuid = 0;
    state.escortGuid = 0;
    state.countsForGroup = true;

    const uint8_t roles = rolesOf(bot, state);
    if ((roles & ROLE_TANK) != 0)
        state.combatRole = CombatRole::Tank;
    else if ((roles & ROLE_HEALER) != 0)
        state.combatRole = CombatRole::Healer;
    else
        state.combatRole = CombatRole::Damage;

    Group* group = bot.getGroup();
    if (group == nullptr)
    {
        state.plan.leaderGuid = bot.getGuidLow();
        return true;
    }

    const GroupView view = readGroup(bot, *group, roles, &state.partyGuids, &state.healerGuids);
    state.plan.leaderGuid = view.follow;
    state.tankGuid = view.tank;
    state.escortGuid = view.escort;
    state.countsForGroup = view.isLowestBot;
    return view.isLowestBot;
}

void BotDungeonFinder::stepInside(Player& bot, BotState& state)
{
    touchSeat(bot.getGuidLow(), true);
    state.finderTimer = 3000;

    // kicked, or the group is gone
    Group* group = bot.getGroup();
    if (!isFinderGroup(group) || group->GetID() != state.finderGroup)
    {
        m_leftGroup.fetch_add(1, std::memory_order_relaxed);
        leaveDungeon(bot, state);
        return;
    }

    // never in a dungeon for ever, and not in a group that has fallen apart
    if (state.finderTime >= worldConfig.bots.finderMaxDungeonMinutes * 60000 || group->MemberCount() < 3)
    {
        (group->MemberCount() < 3 ? m_leftGroup : m_leftTime).fetch_add(1, std::memory_order_relaxed);
        leaveDungeon(bot, state);
        return;
    }

    const bool isLowestBot = applyRoles(bot, state);

    if (!state.finderFinished && sLfgMgr.GetState(bot.getGuid()) == LFG_STATE_FINISHED_DUNGEON)
    {
        // the last boss is dead, the finder has given its reward
        state.finderFinished = true;
        state.finderIdle = 0;

        if (isLowestBot)
            m_dungeons.fetch_add(1, std::memory_order_relaxed);
    }

    if (state.finderFinished)
    {
        // time to loot, then out
        state.finderIdle += 3000;
        if (state.finderIdle >= LootTime && !bot.isInCombat())
            leaveDungeon(bot, state);
        return;
    }

    // Nothing left to fight, or nobody goes on: a dungeon without an end for the finder, a
    // way the party does not find, a player who has gone away.
    if (bot.isInCombat() || state.targetGuid != 0)
        state.finderIdle = 0;
    else
        state.finderIdle += 3000;

    if (state.finderIdle >= IdleLimit)
    {
        m_leftIdle.fetch_add(1, std::memory_order_relaxed);
        leaveDungeon(bot, state);
    }
}

void BotDungeonFinder::leaveDungeon(Player& bot, BotState& state)
{
    bot.eventAttackStop();

    Group* group = bot.getGroup();
    if (isFinderGroup(group))
        leaveGroup(bot, *group);

    sLfgMgr.RemovePlayerData(bot.getGuid());
    dropSeat(bot.getGuidLow());

    // back to what it did before
    state.plan = state.finderPlan;
    state.finderPlan = Plan{};

    state.finderStage = static_cast<uint8_t>(FinderStage::None);
    state.finderLeaving = true;
    state.finderFinished = false;
    state.finderTime = 0;
    state.finderIdle = 0;
    state.finderGroup = 0;
    state.finderProposal.store(0);
    state.finderTimer = 120000 + Util::getRandomUInt(180000);

    state.targetGuid = 0;
    state.lootGuid = 0;
    state.partyGuids.clear();
    state.healerGuids.clear();
    state.tankGuid = 0;
    state.escortGuid = 0;
    state.countsForGroup = false;
    BotMgr::clearDungeonVisit(state);
    state.combatRole = CombatRole::Damage;
    state.roleTimer = 0;
    state.dungeonStage = 0;
    state.dungeonTimer = 0;
    state.dungeonTries = 0;
    state.enterTimer = 0;
    state.doorTimer = 0;

    queueExit(bot, state, true);
}

void BotDungeonFinder::countCleared()
{
    m_cleared.fetch_add(1, std::memory_order_relaxed);
}

void BotDungeonFinder::abandon(Player& bot, BotState& state)
{
    if (isInside(state))
        leaveDungeon(bot, state);
}

bool BotDungeonFinder::stepLeaving(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (bot.GetMapId() != state.finderMap)
    {
        // outside: from here the bot finds back to its place like after a login
        state.finderLeaving = false;
        state.finderMap = 0;
        state.finderTime = 0;
        state.hasHome = false;
        return false;
    }

    // still in the dungeon: the way out did not work, the bot is put at its place
    state.finderTime += thinkTime;
    if (state.finderTime >= ExitRetry)
    {
        state.finderTime = 0;
        queueExit(bot, state, false);
    }

    return true;
}

void BotDungeonFinder::giveUp(Player& bot, BotState& state, bool leaveGroupToo)
{
    const uint64_t guid = bot.getGuid();

    if (leaveGroupToo)
    {
        Group* group = bot.getGroup();
        if (isFinderGroup(group))
            leaveGroup(bot, *group);
    }

    // Out of the queue and out of an open offer, what the leave button of the client does.
    // A bot whose state the finder has lost is put back into the state of the queue first,
    // the finder takes nobody out of the queue who is not in that state.
    const FinderStage stage = static_cast<FinderStage>(state.finderStage);
    const bool wasWaiting = stage == FinderStage::Queued || stage == FinderStage::Proposal || stage == FinderStage::Answered;

    const LfgState lfgState = sLfgMgr.GetState(guid);
    if (lfgState == LFG_STATE_QUEUED || lfgState == LFG_STATE_PROPOSAL)
    {
        sLfgMgr.Leave(&bot);
    }
    else if (wasWaiting && lfgState != LFG_STATE_NONE)
    {
        sLfgMgr.SetState(guid, LFG_STATE_QUEUED);
        sLfgMgr.Leave(&bot);
    }

    sLfgMgr.RemovePlayerData(guid);
    dropSeat(bot.getGuidLow());

    state.finderStage = static_cast<uint8_t>(FinderStage::None);
    state.finderTime = 0;
    state.finderIdle = 0;
    state.finderAcceptIn = 0;
    state.finderGroup = 0;
    state.finderMap = 0;
    state.finderProposal.store(0);
    state.finderTimer = 60000 + Util::getRandomUInt(120000);
}

void BotDungeonFinder::leaveGroup(Player& bot, Group& group) const
{
    // The core keeps a group of the finder when its last member has left. The last one out
    // takes the group along.
    if (group.MemberCount() <= 1)
    {
        sLfgMgr.RemoveGroupData(group.GetID());
        group.m_disbandOnNoMembers = true;
    }

    // what leaving a party does for a player
    group.RemovePlayer(bot.getPlayerInfo());
}

void BotDungeonFinder::queueExit(Player& bot, BotState const& state, bool withFinder) const
{
    // A change of map takes the player out of its map. That must not happen in the middle of
    // the update of that player, so the map does it before its next update.
    WorldMap* map = bot.getWorldMap();
    if (map == nullptr)
        return;

    const uint32_t guidLow = bot.getGuidLow();
    const uint32_t homeMap = state.plan.homeMap;
    const LocationVector home(state.plan.home.x, state.plan.home.y, state.plan.home.z + 0.5f, state.plan.home.o);

    map->queueMapTask([map, guidLow, homeMap, home, withFinder]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || !player->isAlive())
            return;

        // the way out of the finder: back to where it took the player from
        if (withFinder && player->hasValidBGEntryPoint() && player->getBGEntryMapId() != player->GetMapId())
            sLfgMgr.TeleportPlayer(player, true);
        else
            player->safeTeleport(homeMap, 0, home);
    });
}
