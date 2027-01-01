/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotDuel.hpp"
#include "BotMgr.hpp"

#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <vector>

using namespace Bots;

namespace
{
    constexpr uint32_t DuelSpell = 7266;            // what the client casts for a challenge
    constexpr uint32_t AnswerTime = 30000;          // ms a bot waits for the answer to its challenge
    constexpr float ChallengeRange = 15.0f;         // yards around a bot in which it challenges somebody
    constexpr uint8_t ReadyHealth = 80;             // percent of health a bot has for a duel

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    uint32_t stamp(uint32_t time)
    {
        return std::max<uint32_t>(time, 1);
    }

    uint32_t nextChallengeIn()
    {
        const uint32_t every = worldConfig.bots.duelChallengeMinutes * 60000;
        return every / 2 + Util::getRandomUInt(every);
    }

    /// has the time and the health for a duel
    bool isReady(Player& bot, BotState const& state)
    {
        WorldMap* map = bot.getWorldMap();
        return bot.isAlive() && !bot.isInCombat() && state.targetGuid == 0 && state.finderStage == 0 && !bot.isOnTaxi() && bot.GetTransport() == nullptr
            && bot.getHealthPct() >= ReadyHealth && map != nullptr && map->getBaseMap() != nullptr && map->getBaseMap()->isWorldMap();
    }
}

BotDuel& BotDuel::getInstance()
{
    static BotDuel mInstance;
    return mInstance;
}

void BotDuel::answer(Player& bot, BotState& state)
{
    Player* challenger = bot.getDuelPlayer();
    WorldSession* session = bot.getSession();
    if (challenger == nullptr || session == nullptr || challenger->getSession() == nullptr || bot.getDuelState() == DUEL_STATE_STARTED)
        return;

    const bool accepts = worldConfig.bots.duelAcceptPercent != 0 && Util::getRandomUInt(99) < worldConfig.bots.duelAcceptPercent
        && isReady(bot, state) && challenger->IsInWorld() && challenger->isAlive() && challenger->getWorldMap() == bot.getWorldMap();

    // the two buttons of the client
    if (!accepts)
    {
        ++m_declined;
        session->performDuelCancel();
        return;
    }

    ++m_accepted;
    session->performDuelAccept();
}

bool BotDuel::step(Player& bot, BotState& state)
{
    DuelState& duel = state.duel;
    Player* opponent = bot.getDuelPlayer();
    const uint32_t now = Util::getMSTime();

    if (opponent == nullptr)
    {
        // it is over: lets go of who it fought
        if (duel.opponentGuid != 0)
        {
            if (state.targetGuid == duel.opponentGuid)
            {
                state.targetGuid = 0;
                bot.eventAttackStop();
                bot.setTargetGuid(0);
            }
            duel.opponentGuid = 0;
        }
        duel.askedAt = 0;
        return false;
    }

    if (bot.getDuelState() != DUEL_STATE_STARTED)
    {
        // (somebody has challenged the bot: the answer comes through its inbox)
        if (duel.askedAt == 0)
            return false;

        // its own challenge: it waits for the answer
        if (isReached(now, duel.askedAt + AnswerTime) || bot.isInCombat())
        {
            duel.askedAt = 0;
            if (WorldSession* session = bot.getSession(); session != nullptr && opponent->getSession() != nullptr)
                session->performDuelCancel();
            return false;
        }
        return true;
    }

    duel.askedAt = 0;
    duel.opponentGuid = opponent->getGuid();
    sBotMgr.setSitting(bot, state, false);
    sBotMgr.setMounted(bot, state, false);
    state.eating = false;

    // the seconds are counted: the two are no enemies yet
    if (bot.getDuelTeam() == 0)
    {
        if (!bot.movespline->Finalized())
            bot.stopMoving();
        else if (!bot.isInFront(opponent))
            bot.setFacing(bot.getAbsoluteAngle(opponent));
        return true;
    }

    // something else has attacked it: that goes on next to the duel
    if (state.targetGuid == 0 && bot.isValidAttackableTarget(opponent))
        state.targetGuid = opponent->getGuid();

    sBotMgr.grindStep(bot, state, false, false);
    return true;
}

bool BotDuel::challengeStep(Player& bot, BotState& state)
{
    DuelState& duel = state.duel;
    if (!worldConfig.bots.duelChallenge || worldConfig.bots.duelChallengeMinutes == 0)
        return false;

    const uint32_t now = Util::getMSTime();
    if (duel.challengeAt == 0)
    {
        duel.challengeAt = stamp(now + nextChallengeIn());
        return false;
    }

    if (!isReached(now, duel.challengeAt))
        return false;

    duel.challengeAt = stamp(now + nextChallengeIn());
    if (!isReady(bot, state) || bot.getGroup() != nullptr || bot.isCastingSpell() || bot.getDuelPlayer() != nullptr)
        return false;

    thread_local std::vector<Player*> s_around;
    s_around.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Player>(bot.GetPosition(), ChallengeRange, s_around);
    std::erase_if(s_around, [&bot](Player* player)
    {
        return player == nullptr || player == &bot || !player->IsInWorld() || !player->isAlive() || player->isInCombat() || player->getDuelPlayer() != nullptr
            || player->isOnTaxi() || player->getTeam() != bot.getTeam() || player->getSession() == nullptr
            || (!player->getSession()->isBot() && !worldConfig.bots.duelChallengePlayers) || !bot.IsWithinLOSInMap(player);
    });
    if (s_around.empty())
        return false;

    Player* opponent = s_around[Util::getRandomUInt(static_cast<uint32_t>(s_around.size()) - 1)];
    sBotMgr.setSitting(bot, state, false);
    sBotMgr.setMounted(bot, state, false);
    if (!bot.movespline->Finalized())
        bot.stopMoving();

    bot.setFacing(bot.getAbsoluteAngle(opponent));
    if (bot.castSpell(opponent, DuelSpell, false) != SPELL_CAST_SUCCESS)
        return false;

    duel.askedAt = stamp(now);
    ++m_challenges;
    return true;
}

DuelTotals BotDuel::getTotals() const
{
    DuelTotals totals;
    totals.accepted = m_accepted.load();
    totals.declined = m_declined.load();
    totals.challenges = m_challenges.load();
    return totals;
}
