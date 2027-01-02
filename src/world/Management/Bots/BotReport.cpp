/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

// What a game master sees of a bot, and how one is put into a state that takes hours to come by
// itself: .bot list, .bot info, .bot wear and .bot town.

#include "BotMgr.hpp"

#include "Management/ItemInterface.h"
#include "Management/ObjectMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/WorldSession.h"
#include "Storage/WDB/WDBStores.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <fmt/format.h>

using namespace Bots;

namespace
{
    constexpr float ListRange = 500.0f;

    std::string_view roleName(Role role)
    {
        switch (role)
        {
            case Role::Simple:  return "starting zone";
            case Role::Solo:    return "alone";
            case Role::City:    return "city";
            case Role::Party:   return "party";
            case Role::Dungeon: return "dungeon party";
            case Role::Raid:    return "raid";
            case Role::Pvp:     return "battlegrounds";
        }

        return "unknown";
    }

    std::string_view combatRoleName(CombatRole role)
    {
        switch (role)
        {
            case CombatRole::Tank:      return "tank";
            case CombatRole::Healer:    return "healer";
            default:                    return "damage";
        }
    }

    std::string placeText(LocationVector const& place)
    {
        return fmt::format("{:.0f} {:.0f} {:.0f}", place.x, place.y, place.z);
    }

    /// what it is busy with, the most urgent first
    std::string doingText(Player& bot, BotState const& state)
    {
        const uint32_t now = Util::getMSTime();
        const auto lasts = [now](uint32_t until) { return until != 0 && static_cast<int32_t>(until - now) > 0; };

        if (!bot.isAlive())
            return fmt::format("dead for {} s", state.deadTimer / 1000);

        if (state.duel.opponentGuid != 0)
            return "in a duel";

        if (bot.isInCombat())
        {
            Unit const* target = bot.getWorldMapUnit(state.targetGuid);
            return target != nullptr ? fmt::format("fights {} ({} % health)", target->getEntry(), target->getHealthPct()) : std::string("in a fight without a target");
        }

        if (bot.getBattleground() != nullptr)
            return fmt::format("battleground, goal {}", static_cast<uint32_t>(state.battle.goal));

        if (bot.isCastingSpell())
            return "casts";

        if (lasts(state.human.breakUntil))
            return fmt::format("takes a break for {} s", (state.human.breakUntil - now) / 1000);

        if (state.eating)
            return "eats or drinks";

        if (state.dungeonEvent.escortGuid != 0)
            return "stays with a creature it has talked to";

        if (state.dungeonEvent.target != 0xFFFF)
            return "goes to something it can use";

        if (state.quest.hands.stage != HandStage::None)
            return "uses something for a quest";

        if (state.fishing.stage != FishingStage::None)
            return "fishes";

        if (state.profession.stage != GatherStage::None)
            return "gathers";

        if (state.errand != 0)
        {
            constexpr std::string_view Errands[] = { "", "on the way to a town", "in a town", "on the way back from a town", "works at its craft in a town" };
            return std::string(Errands[std::min<size_t>(state.errand, std::size(Errands) - 1)]);
        }

        if (state.travelling)
            return fmt::format("on the way to {}", placeText(state.travelTarget));

        return bot.isMoving() ? "walks" : "stands";
    }
}

std::string BotMgr::describeBot(Player& bot, BotState const& state)
{
    return fmt::format("{}, level {}, {}, {}: {}", bot.getName(), bot.getLevel(), roleName(state.plan.role), combatRoleName(state.combatRole), doingText(bot, state));
}

std::vector<std::string> BotMgr::describeBotFully(Player& bot, BotState const& state)
{
    std::vector<std::string> lines;
    lines.push_back(describeBot(bot, state));

    const uint32_t freeSlots = bot.getItemInterface()->CalculateFreeSlots(nullptr);
    lines.push_back(fmt::format("map {} instance {} at {}, health {} %, money {} copper, free bag slots {}, gear {} %", bot.GetMapId(), bot.GetInstanceID(),
        placeText(bot.GetPosition()), bot.getHealthPct(), bot.getCoinage(), freeSlots, BotUpkeep::lowestDurability(bot)));

    if (state.hasHome)
        lines.push_back(fmt::format("hunting ground at {}, {:.0f} yards away", placeText(state.home), bot.GetPosition().getExactDist(state.home)));

    WalkState const& walk = state.walk;
    if (walk.hasGoal)
    {
        lines.push_back(fmt::format("walks to {}, {:.0f} yards left, {} of {} gates, {}, without getting ahead for {} ms, {} recoveries", placeText(walk.goal),
            BotWalk::getRemaining(bot, walk, walk.goal), walk.leg, walk.legs.size(), walk.isOnRoad ? "on a known road" : "no road known", walk.watch.getStall(), walk.watch.getRecoveries()));
    }
    if (BotFly::isInAir(state.fly))
        lines.push_back(fmt::format("flies to {}, {:.0f} yards left, {} times something was in its way", placeText(state.fly.landing), bot.GetPosition().getExactDist(state.fly.landing), state.fly.blocked));
    if (state.swim.isSwimming)
        lines.push_back(fmt::format("swims, {} s of breath{}", bot.m_underwaterTime / 1000, state.swim.isSurfacing ? ", comes up for air" : ""));
    if (state.travel.stage != TravelStage::None)
        lines.push_back(fmt::format("journey: {} for {} s, {} s in all, expected {} s from the last choice, {} s on the ground", BotTravel::nameOf(state.travel.stage), state.travel.stageTime / 1000, state.travel.journeyTime / 1000, state.travel.expectedTime / 1000, state.travel.groundTime / 1000));
    if (walk.failed.size() != 0)
        lines.push_back(fmt::format("places given up {}, the last one: {}", walk.failed.size(), BotWalk::nameOf(walk.failed.getLastFailure())));

    if (state.goals.current != GoalKind::None)
        lines.push_back(fmt::format("goal: {} (score {:.0f})", nameOf(state.goals.current), state.goals.score));
    if (state.training.trip.entry != 0)
        lines.push_back(fmt::format("could go to {} for {} {}, {:.0f} yards away", state.training.trip.entry, state.training.trip.lessons, state.training.trip.isMount ? "mount" : "lessons", bot.GetPosition().getExactDist2d(state.training.trip.place)));
    lines.push_back(fmt::format("errands given up {}, nothing done for {} s", state.goals.memory.size(), state.goals.watch.getIdleTime() / 1000));

    for (uint32_t i = 0; i < state.quest.heldCount; ++i)
        lines.push_back(fmt::format("quest {}, progress {}, failed to hand in {} times", state.quest.held[i].questId, state.quest.held[i].progress, state.quest.held[i].failures));

    if (state.leadsNow)
        lines.push_back(fmt::format("goes first in its dungeon: bosses killed {}, wipes {}, levers and talks {}", state.bossKills, state.visitWipes, state.dungeonEvent.uses));

    return lines;
}

// The bot can be on another map than the one who asks, so the map of the bot does it and sends
// the answer.
bool BotMgr::queueForBot(Player const& caller, uint32_t botGuidLow, std::function<std::vector<std::string>(Player&, BotState&)> work)
{
    Player* bot = sObjectMgr.getPlayer(botGuidLow);
    WorldMap* map = bot != nullptr && bot->IsInWorld() ? bot->getWorldMap() : nullptr;
    if (map == nullptr || bot->getSession() == nullptr || bot->getSession()->getBotState() == nullptr)
        return false;

    map->queueMapTask([map, botGuidLow, callerGuidLow = caller.getGuidLow(), work = std::move(work)]()
    {
        Player* target = sObjectMgr.getPlayer(botGuidLow);
        if (target == nullptr || !target->IsInWorld() || target->getWorldMap() != map || target->getSession() == nullptr)
            return;

        BotState* state = target->getSession()->getBotState();
        if (state == nullptr)
            return;

        const std::vector<std::string> lines = work(*target, *state);

        Player const* reader = sObjectMgr.getPlayer(callerGuidLow);
        if (reader == nullptr || reader->getSession() == nullptr)
            return;

        for (std::string const& line : lines)
            reader->getSession()->sendSystemMessagePacket(line);
    });
    return true;
}

bool BotMgr::reportBot(Player const& caller, uint32_t botGuidLow)
{
    return queueForBot(caller, botGuidLow, [](Player& bot, BotState& state) { return describeBotFully(bot, state); });
}

uint32_t BotMgr::listBots(Player const& caller, uint32_t count)
{
    struct Near
    {
        float distance;
        uint32_t guidLow;
    };
    std::vector<Near> found;

    std::vector<uint32_t> candidates;
    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        for (Record const& record : m_records)
        {
            if (record.wanted)
                candidates.push_back(record.guidLow);
        }
    }

    for (const uint32_t guidLow : candidates)
    {
        Player const* bot = sObjectMgr.getPlayer(guidLow);
        if (bot == nullptr || !bot->IsInWorld() || bot->getWorldMap() != caller.getWorldMap())
            continue;

        const float distance = caller.GetPosition().getExactDist(bot->GetPosition());
        if (distance <= ListRange)
            found.push_back({ distance, guidLow });
    }

    std::sort(found.begin(), found.end(), [](Near const& left, Near const& right) { return left.distance < right.distance; });

    uint32_t listed = 0;
    for (Near const& near : found)
    {
        if (listed >= count)
            break;

        if (queueForBot(caller, near.guidLow, [distance = near.distance](Player& bot, BotState& state) { return std::vector<std::string>{ fmt::format("{:.0f} yd: {}", distance, describeBot(bot, state)) }; }))
            ++listed;
    }

    return listed;
}

bool BotMgr::wearBot(Player const& caller, uint32_t botGuidLow, uint32_t percent)
{
    return queueForBot(caller, botGuidLow, [percent](Player& bot, BotState& state)
    {
        for (int16_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            Item* item = bot.getItemInterface()->GetInventoryItem(slot);
            if (item == nullptr || item->getMaxDurability() == 0)
                continue;

            item->setDurability(item->getMaxDurability() * percent / 100);
            item->setDirty();
        }

        // it looks at once
        state.bagTimer = 0;
        return std::vector<std::string>{ fmt::format("{}: the equipment is at {} %", bot.getName(), BotUpkeep::lowestDurability(bot)) };
    });
}

bool BotMgr::sendBotToTown(Player const& caller, uint32_t botGuidLow)
{
    return queueForBot(caller, botGuidLow, [](Player& bot, BotState& state)
    {
        const bool isFree = state.hasHome && state.errand == 0 && !state.travelling && state.plan.role == Role::Solo && bot.isAlive() && !bot.isInCombat();
        const bool isSent = isFree && sBotMgr.startTownErrand(bot, state);
        return std::vector<std::string>{ fmt::format("{} {}", bot.getName(), isSent ? "goes to a town" : isFree ? "has no town in reach" : "is busy, or does not hunt alone") };
    });
}
