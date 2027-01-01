/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotSocial.hpp"
#include "BotHuman.hpp"
#include "BotCombat.hpp"
#include "BotMgr.hpp"

#include "Chat/ChatDefines.hpp"
#include "Logging/Log.hpp"
#include "Management/Group.h"
#include "Management/LFG/LFGMgr.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Server/PacketBroadcast.hpp"
#include "Server/Packets/MsgPetitionDecline.h"
#include "Server/Packets/MsgRaidReadyCheckConfirm.h"
#include "Server/Packets/SmsgDuelComplete.h"
#include "Server/Packets/SmsgGroupDecline.h"
#include "Server/Packets/SmsgMessageChat.h"
#include "Server/Packets/SmsgRaidReadyCheckCompleted.h"
#include "Server/Packets/SmsgRaidReadyCheckConfirm.h"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"
#include "WoWGuid.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <utility>

using namespace Bots;
using namespace AscEmu::Packets;

namespace
{
    // a bot nobody has shown a sign of life for is not with a player any more (it logged out)
    constexpr uint32_t SeatTimeoutSeconds = 90;
    constexpr uint32_t SeatTouchTime = 10000;       // ms between two signs of life

    constexpr size_t InboxLimit = 16;               // requests a bot keeps, more are dropped
    constexpr size_t WhisperLimit = 64;             // characters of a whisper that are read

    constexpr uint32_t GroupLookTime = 5000;        // ms between two looks at the group
    constexpr uint32_t GroupCheckTime = 60000;      // ms between two looks of a bot without a player at its group
    constexpr uint32_t ScanTime = 1000;             // ms between two looks for what attacks the group
    constexpr uint32_t ArriveTime = 3000;           // ms the player stands on another map before the bot comes after it
    constexpr uint32_t FollowRetry = 10000;         // ms after which the way to the player is asked for again
    constexpr uint32_t ExitRetry = 15000;           // ms after which the way out of a dungeon is asked for again
    constexpr float FarRange = 40.0f;               // yards from which the bot counts as left behind
    constexpr float CatchUpRange = 150.0f;          // yards from which it is put next to the player at once
    constexpr uint32_t ApartLimit = 20000;          // ms left behind after which it is put next to the player
    constexpr float CorpseRange = 30.0f;            // yards in which it loots when told to
    constexpr uint32_t LootOrderTime = 30000;       // ms an order to loot lasts
    constexpr uint32_t ReleaseWait = 60000;         // ms a dead bot waits next to the player before it releases
    constexpr float ReleaseRange = 100.0f;          // ... and how near the player has to be
    constexpr uint32_t GreetPercent = 70;           // chance that a bot says hello in a group it comes into
    constexpr uint32_t ReplyEverySeconds = 120;     // small talk for the same player, not more often

    const char* const ChatReplies[] =
    {
        "hey",
        "hi :)",
        "sorry, busy right now",
        "not now, sorry",
        "can't talk, in the middle of something",
        "one sec",
        "?",
    };

    const char* const HelpText = "orders: follow, stay, attack, tank, heal, dps, loot, leave, help";

    void countDown(uint32_t& timer, uint32_t diff)
    {
        timer = timer > diff ? timer - diff : 0;
    }

    bool onContinent(Player& bot)
    {
        WorldMap* map = bot.getWorldMap();
        return map != nullptr && map->getBaseMap() != nullptr && map->getBaseMap()->isWorldMap();
    }

    uint8_t roleValue(CombatRole role)
    {
        return static_cast<uint8_t>(static_cast<uint8_t>(role) + 1);
    }

    /// the first word of a whisper in lower case, without what follows its letters
    std::string firstWord(std::string const& text)
    {
        std::string word;
        for (const char character : text)
        {
            if (character == ' ' || character == '\t')
            {
                if (word.empty())
                    continue;
                break;
            }

            word.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));
        }

        while (!word.empty() && std::isalpha(static_cast<unsigned char>(word.back())) == 0)
            word.pop_back();

        return word;
    }

    /// a whisper of the bot to a player, the packet the chat handler sends to who is whispered to
    void whisper(Player& bot, uint32_t receiverGuid, std::string const& text)
    {
        Player* receiver = sObjectMgr.getPlayer(receiverGuid);
        if (receiver == nullptr)
            return;

        WorldSession* session = receiver->getSession();
        if (session == nullptr || session->isBot())
            return;

        SmsgMessageChat messagePacket(CHAT_MSG_WHISPER, LANG_UNIVERSAL, 0, text, bot.getGuid());
        session->sendManagedPacket(messagePacket);
    }
}

BotSocial& BotSocial::getInstance()
{
    static BotSocial mInstance;
    return mInstance;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Any thread: the inbox

void BotSocial::push(BotState& state, SocialRequest&& request, uint32_t delay) const
{
    SocialState& social = state.social;
    request.dueAt = Util::getMSTime() + delay;

    {
        std::lock_guard<std::mutex> guard(social.inboxMutex);

        // somebody who asks again and again fills nothing up
        if (social.inbox.size() >= InboxLimit)
            return;

        // the same question again (a check that is sent with every answer of another member)
        if (request.type != SocialRequestType::Command && request.type != SocialRequestType::Chat)
        {
            for (SocialRequest const& waiting : social.inbox)
            {
                if (waiting.type == request.type && waiting.senderGuid == request.senderGuid)
                    return;
            }
        }

        social.inbox.push_back(std::move(request));
    }

    social.hasRequests.store(true, std::memory_order_release);
}

void BotSocial::onGroupInvite(BotState& state, uint32_t inviterGuid) const
{
    SocialRequest request;
    request.type = SocialRequestType::GroupInvite;
    request.senderGuid = inviterGuid;

    // like somebody who reads the invitation first
    push(state, std::move(request), 1500 + Util::getRandomUInt(2500));
}

void BotSocial::onWhisper(Player& bot, Player& sender, std::string const& text)
{
    WorldSession* botSession = bot.getSession();
    WorldSession* senderSession = sender.getSession();
    if (botSession == nullptr || senderSession == nullptr || senderSession->isBot())
        return;

    BotState* state = botSession->getBotState();
    if (state == nullptr)
        return;

    SocialRequest request;
    request.senderGuid = sender.getGuidLow();

    // (whether the two are still in one group is looked at again when the bot answers)
    Group const* group = sender.getGroup();
    if (group != nullptr && group == bot.getGroup() && worldConfig.bots.socialWhisperCommands)
    {
        request.type = SocialRequestType::Command;
        request.text = text.substr(0, WhisperLimit);
        push(*state, std::move(request), 700 + Util::getRandomUInt(800));
        return;
    }

    // somebody else: a line of small talk, rarely, and not again for a while
    if (!worldConfig.bots.socialChatReplies || Util::getRandomUInt(2) != 0 || !takeReplySlot(request.senderGuid))
        return;

    request.type = SocialRequestType::Chat;
    push(*state, std::move(request), 2000 + Util::getRandomUInt(4000));
}

void BotSocial::onDuelRequest(BotState& state, uint32_t challengerGuid) const
{
    SocialRequest request;
    request.type = SocialRequestType::Duel;
    request.senderGuid = challengerGuid;
    push(state, std::move(request), 1500 + Util::getRandomUInt(2000));
}

void BotSocial::onTextEmote(Player& bot, Player& sender, uint32_t textEmote) const
{
    WorldSession* botSession = bot.getSession();
    WorldSession* senderSession = sender.getSession();
    if (!worldConfig.bots.humanEnabled || !worldConfig.bots.humanEmotes || botSession == nullptr || senderSession == nullptr || senderSession->isBot())
        return;

    BotState* state = botSession->getBotState();
    const uint32_t answer = BotHuman::answerTo(textEmote);
    if (state == nullptr || answer == 0)
        return;

    SocialRequest request;
    request.type = SocialRequestType::Emote;
    request.senderGuid = sender.getGuidLow();
    request.value = answer;
    push(*state, std::move(request), 1000 + Util::getRandomUInt(2000));
}

void BotSocial::onPartyChat(Player& sender, std::string const& text) const
{
    WorldSession* senderSession = sender.getSession();
    Group* group = sender.getGroup();
    PartyLine line = PartyLine::Greeting;
    if (!worldConfig.bots.humanEnabled || !worldConfig.bots.humanPartyChat || group == nullptr || senderSession == nullptr || senderSession->isBot()
        || !BotHuman::findAnswer(text, line))
    {
        return;
    }

    // one or two of them answer, not a choir
    uint32_t answers = 0;
    group->Lock();
    if (auto* const subGroup = group->GetSubGroup(sender.getSubGroupSlot()))
    {
        for (auto* const member : subGroup->getGroupMembers())
        {
            Player* player = member != nullptr ? sObjectMgr.getPlayer(member->guid) : nullptr;
            WorldSession* session = player != nullptr ? player->getSession() : nullptr;
            BotState* state = session != nullptr ? session->getBotState() : nullptr;
            if (state == nullptr || answers >= 2 || (answers != 0 && Util::getRandomUInt(1) != 0))
                continue;

            SocialRequest request;
            request.type = SocialRequestType::PartyLine;
            request.senderGuid = sender.getGuidLow();
            request.value = static_cast<uint32_t>(line);
            push(*state, std::move(request), 1500 + Util::getRandomUInt(3500));
            ++answers;
        }
    }
    group->Unlock();
}

void BotSocial::onTradeRequest(BotState& state, uint32_t traderGuid) const
{
    SocialRequest request;
    request.type = SocialRequestType::Trade;
    request.senderGuid = traderGuid;
    push(state, std::move(request), 1500 + Util::getRandomUInt(2000));
}

void BotSocial::onGuildInvite(BotState& state, uint32_t inviterGuid) const
{
    SocialRequest request;
    request.type = SocialRequestType::GuildInvite;
    request.senderGuid = inviterGuid;
    push(state, std::move(request), 2000 + Util::getRandomUInt(3000));
}

void BotSocial::onCharterOffer(BotState& state, uint32_t leaderGuid) const
{
    SocialRequest request;
    request.type = SocialRequestType::Charter;
    request.senderGuid = leaderGuid;
    push(state, std::move(request), 2000 + Util::getRandomUInt(3000));
}

void BotSocial::onReadyCheck(BotState& state, uint32_t leaderGuid, bool tracked) const
{
    SocialRequest request;
    request.type = SocialRequestType::ReadyCheck;
    request.senderGuid = leaderGuid;
    request.value = tracked ? 1 : 0;
    push(state, std::move(request), 1000 + Util::getRandomUInt(2000));
}

void BotSocial::onRoleCheck(BotState& state, Player const& bot, LfgRoleCheck const& roleCheck) const
{
    if (roleCheck.state != LFG_ROLECHECK_INITIALITING)
        return;

    // the bot has said its role: this is the answer of another member
    const auto own = roleCheck.roles.find(bot.getGuid());
    if (own == roleCheck.roles.end() || own->second != ROLE_NONE)
        return;

    // the roles the players of the group have taken, the bots take what is left
    uint8_t taken = 0;
    for (const auto& [memberGuid, roles] : roleCheck.roles)
    {
        if (roles == ROLE_NONE)
            continue;

        WoWGuid wowGuid;
        wowGuid.init(memberGuid);

        Player* member = sObjectMgr.getPlayer(wowGuid.getCounter());
        if (member != nullptr && member->getSession() != nullptr && !member->getSession()->isBot())
            taken |= roles;
    }

    WoWGuid leaderGuid;
    leaderGuid.init(roleCheck.leader);

    SocialRequest request;
    request.type = SocialRequestType::RoleCheck;
    request.senderGuid = leaderGuid.getCounter();
    request.value = taken;
    push(state, std::move(request), 1000 + Util::getRandomUInt(1500));
}

void BotSocial::onSummon(BotState& state, uint32_t summonerGuid, uint32_t mapId, uint32_t instanceId, LocationVector const& position) const
{
    SocialRequest request;
    request.type = SocialRequestType::Summon;
    request.senderGuid = summonerGuid;
    request.mapId = mapId;
    request.instanceId = instanceId;
    request.position = position;
    push(state, std::move(request), 2000 + Util::getRandomUInt(2000));
}

bool BotSocial::takeReplySlot(uint32_t senderGuid)
{
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::mutex> guard(m_replyMutex);

    const auto itr = m_replies.find(senderGuid);
    if (itr != m_replies.end() && itr->second + ReplyEverySeconds > now)
        return false;

    // the players of long ago are forgotten
    if (m_replies.size() >= 2000)
        std::erase_if(m_replies, [now](const auto& entry) { return entry.second + ReplyEverySeconds <= now; });

    m_replies[senderGuid] = now;
    return true;
}

//////////////////////////////////////////////////////////////////////////////////////////
// World thread

void BotSocial::touchSeat(uint32_t guidLow)
{
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::mutex> guard(m_seatMutex);
    m_seats[guidLow] = now;
}

void BotSocial::dropSeat(uint32_t guidLow)
{
    std::lock_guard<std::mutex> guard(m_seatMutex);
    m_seats.erase(guidLow);
}

bool BotSocial::isBusy(uint32_t guidLow) const
{
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::mutex> guard(m_seatMutex);
    const auto itr = m_seats.find(guidLow);
    return itr != m_seats.end() && itr->second + SeatTimeoutSeconds >= now;
}

SocialTotals BotSocial::getTotals() const
{
    SocialTotals totals;
    totals.invitesAccepted = m_invitesAccepted.load(std::memory_order_relaxed);
    totals.invitesDeclined = m_invitesDeclined.load(std::memory_order_relaxed);
    totals.commands = m_commands.load(std::memory_order_relaxed);
    return totals;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread of the bot: the answers

void BotSocial::handleRequests(Player& bot, BotState& state)
{
    SocialState& social = state.social;

    if (social.hasRequests.exchange(false, std::memory_order_acq_rel))
    {
        std::lock_guard<std::mutex> guard(social.inboxMutex);
        for (SocialRequest& request : social.inbox)
            social.pending.push_back(std::move(request));
        social.inbox.clear();
    }

    // Each one after its moment, like by somebody who reads first. Nothing is locked here:
    // an answer goes through the group, the dungeon finder and the session of the player.
    const uint32_t now = Util::getMSTime();
    for (size_t i = 0; i < social.pending.size();)
    {
        if (static_cast<int32_t>(social.pending[i].dueAt - now) > 0)
        {
            ++i;
            continue;
        }

        const SocialRequest request = std::move(social.pending[i]);
        social.pending.erase(social.pending.begin() + static_cast<std::ptrdiff_t>(i));
        answer(bot, state, request);
    }
}

void BotSocial::answer(Player& bot, BotState& state, SocialRequest const& request)
{
    if (!bot.IsInWorld() || bot.getSession() == nullptr)
        return;

    switch (request.type)
    {
        case SocialRequestType::GroupInvite:
            answerGroupInvite(bot, state, request);
            break;

        case SocialRequestType::Command:
            answerCommand(bot, state, request);
            break;

        case SocialRequestType::Chat:
            answerChat(bot, request);
            break;

        case SocialRequestType::Duel:
            answerDuel(bot);
            break;

        case SocialRequestType::Trade:
            // what the cancel button of the trade window does, the other side is told
            bot.cancelTrade(false);
            break;

        case SocialRequestType::GuildInvite:
            answerGuildInvite(bot, request);
            break;

        case SocialRequestType::Charter:
            answerCharter(bot, request);
            break;

        case SocialRequestType::ReadyCheck:
            answerReadyCheck(bot, request);
            break;

        case SocialRequestType::RoleCheck:
            answerRoleCheck(bot, state, request);
            break;

        case SocialRequestType::Summon:
            answerSummon(bot, state, request);
            break;

        case SocialRequestType::Emote:
            if (Player* player = bot.getWorldMapPlayer(WoWGuid(request.senderGuid, 0, HIGHGUID_TYPE_PLAYER).getRawGuid()))
                sBotHuman.emoteBack(bot, state, *player, request.value);
            break;

        case SocialRequestType::PartyLine:
            sBotHuman.say(bot, state, static_cast<PartyLine>(request.value), 100);
            break;
    }
}

bool BotSocial::isFree(Player& bot, BotState const& state) const
{
    // a bot that hunts alone or stands in a city, with nothing going on that it cannot leave
    if (state.plan.role != Role::Solo && state.plan.role != Role::City)
        return false;

    if (!state.prepared || !bot.isAlive() || bot.isTransferPending())
        return false;

    if (state.social.stage != SocialStage::None || bot.getGroup() != nullptr)
        return false;

    if (state.finderStage != 0 || state.finderLeaving)
        return false;

    if (bot.getBattleground() != nullptr || bot.isQueuedForBg() || bot.hasQueuedBgInstanceId())
        return false;

    if (bot.isOnTaxi() || bot.isInFlight() || bot.GetTransport() != nullptr)
        return false;

    // (a visit to the auction house has tasks of the map under way)
    return state.auction.stage == AuctionStage::None;
}

void BotSocial::answerGroupInvite(Player& bot, BotState& state, SocialRequest const& request)
{
    // somebody else invited it in the meantime, or the invitation is gone
    if (bot.getGroupInviterId() != request.senderGuid)
        return;

    Player* inviter = sObjectMgr.getPlayer(request.senderGuid);
    WorldSession* inviterSession = inviter != nullptr ? inviter->getSession() : nullptr;
    if (inviterSession == nullptr)
    {
        bot.setGroupInviterId(0);
        return;
    }

    // (a player of the other side gets as far as this only as a game master, or on a realm
    // that allows such groups: the spells of the bot would not work on its members)
    bool accepts = worldConfig.bots.socialAcceptInvites && !inviterSession->isBot() && inviter->getTeam() == bot.getTeam()
        && isFree(bot, state) && Util::getRandomUInt(99) < worldConfig.bots.socialInvitePercent;

    Group* group = inviter->getGroup();
    if (accepts && group != nullptr && (group->IsFull() || group->isBGGroup()))
        accepts = false;

    // From here on the steps of the handlers of the two answers of a client, on the thread
    // of the one who was invited as there.
    bot.setGroupInviterId(0);
    inviter->setGroupInviterId(0);

    if (accepts)
    {
        if (group == nullptr)
        {
            group = sObjectMgr.createGroup();
            if (group != nullptr)
            {
                group->AddMember(inviter->getPlayerInfo());
                group->AddMember(bot.getPlayerInfo());
                group->m_difficulty = inviter->getDungeonDifficulty();
            }
        }
        else
        {
            group->AddMember(bot.getPlayerInfo());
        }

        // (the group can have filled up since the look above)
        accepts = group != nullptr && bot.getGroup() == group;
    }

    if (!accepts)
    {
        SmsgGroupDecline declinePacket(bot.getName());
        inviterSession->sendManagedPacket(declinePacket);

        m_invitesDeclined.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    bot.setDungeonDifficulty(group->m_difficulty);
    bot.sendDungeonDifficultyPacket();

    m_invitesAccepted.fetch_add(1, std::memory_order_relaxed);
    begin(bot, state, request.senderGuid);
}

void BotSocial::answerCommand(Player& bot, BotState& state, SocialRequest const& request)
{
    SocialState& social = state.social;

    // an order counts from a player of the group the bot is in now
    Group const* group = bot.getGroup();
    Player* sender = sObjectMgr.getPlayer(request.senderGuid);
    if (social.stage != SocialStage::Following || group == nullptr || sender == nullptr || sender->getGroup() != group
        || sender->getSession() == nullptr || sender->getSession()->isBot() || !worldConfig.bots.socialWhisperCommands)
    {
        return;
    }

    const std::string word = firstWord(request.text);
    const uint32_t now = Util::getMSTime();
    std::string reply;

    if (word == "follow")
    {
        social.staying = false;
        reply = "ok, I follow you";
    }
    else if (word == "stay")
    {
        social.staying = true;
        if (!bot.isInCombat())
            bot.stopMoving();
        reply = "ok, I stay here";
    }
    else if (word == "attack")
    {
        // what the player has selected, when the bot can see it from its map and may attack it
        Unit* target = sender->getTargetGuid() != 0 ? bot.getWorldMapUnit(sender->getTargetGuid()) : nullptr;
        if (target != nullptr && target->isAlive() && bot.isValidAttackableTarget(target) && bot.CalcDistance(target) < worldConfig.bots.leashRange)
        {
            social.attackGuid = target->getGuid();
            reply = "attacking";
        }
        else
        {
            reply = "I cannot attack that";
        }
    }
    else if (word == "tank" || word == "heal" || word == "dps")
    {
        CombatRole role = CombatRole::Damage;
        if (word == "tank")
            role = CombatRole::Tank;
        else if (word == "heal")
            role = CombatRole::Healer;

        if ((role == CombatRole::Tank && !Bots::canTank(bot.getClass())) || (role == CombatRole::Healer && !Bots::canHeal(bot.getClass())))
        {
            reply = "my class cannot do that";
        }
        else
        {
            // the other bots of the group read it at their next look and take what is left
            social.forcedRole.store(roleValue(role), std::memory_order_relaxed);
            social.groupTimer = GroupLookTime;
            applyRoles(bot, state);
            reply = role == CombatRole::Tank ? "ok, I tank" : (role == CombatRole::Healer ? "ok, I heal" : "ok, I do damage");
        }
    }
    else if (word == "loot")
    {
        social.lootUntil = now + LootOrderTime;
        if (social.lootUntil == 0)
            social.lootUntil = 1;
        reply = "ok, looting";
    }
    else if (word == "leave")
    {
        whisper(bot, request.senderGuid, "ok, see you");
        m_commands.fetch_add(1, std::memory_order_relaxed);
        leave(bot, state);
        return;
    }
    else if (word == "help")
    {
        reply = HelpText;
    }
    else
    {
        // not an order: a hint now and then
        if (worldConfig.bots.socialChatReplies && takeReplySlot(request.senderGuid))
            whisper(bot, request.senderGuid, "I only know a few orders, whisper me help");
        return;
    }

    m_commands.fetch_add(1, std::memory_order_relaxed);
    whisper(bot, request.senderGuid, reply);
}

void BotSocial::answerChat(Player& bot, SocialRequest const& request)
{
    if (!worldConfig.bots.socialChatReplies)
        return;

    constexpr uint32_t replyCount = static_cast<uint32_t>(sizeof(ChatReplies) / sizeof(ChatReplies[0]));
    whisper(bot, request.senderGuid, ChatReplies[Util::getRandomUInt(replyCount - 1)]);
}

void BotSocial::answerDuel(Player& bot) const
{
    // what the decline button does: both are told that the duel is over, the flag goes
    Player* challenger = bot.getDuelPlayer();
    if (challenger == nullptr || bot.getDuelState() == DUEL_STATE_STARTED)
        return;

    SmsgDuelComplete completePacket(1);
    bot.getSession()->sendManagedPacket(completePacket);
    if (WorldSession* session = challenger->getSession())
        session->sendManagedPacket(completePacket);

    bot.cancelDuel();
}

void BotSocial::answerGuildInvite(Player& bot, SocialRequest const& request) const
{
    if (bot.getInvitedByGuildId() == 0)
        return;

    // what the decline button does
    bot.setInvitedByGuildId(0);
    if (bot.getGuild() == nullptr)
        bot.setGuildId(0);

    // the core tells the one who invited nothing: a word, so that it does not wait
    if (worldConfig.bots.socialChatReplies)
        whisper(bot, request.senderGuid, "no thanks, I am not looking for a guild");
}

void BotSocial::answerCharter(Player& bot, SocialRequest const& request) const
{
    // what the decline button of the charter does: its owner is told
    Player* leader = sObjectMgr.getPlayer(request.senderGuid);
    WorldSession* session = leader != nullptr ? leader->getSession() : nullptr;
    if (session == nullptr)
        return;

    MsgPetitionDecline declinePacket(bot.getGuid());
    session->sendManagedPacket(declinePacket);
}

void BotSocial::answerReadyCheck(Player& bot, SocialRequest const& request) const
{
    Group* group = bot.getGroup();
    if (group == nullptr)
        return;

    if (request.value != 0)
    {
        // the group counts the answers and ends the check with the last one
        if (!group->readyCheckInProgress())
            return;

        const WoWGuid groupGuid(group->GetID(), 0, HIGHGUID_TYPE_GROUP);

        SmsgRaidReadyCheckConfirm confirmPacket(groupGuid, bot.getGuid(), true);
        PacketBroadcast::sendFromGroup(*group, confirmPacket);

        group->readyCheckMemberResponded(bot.getGuidLow());

        if (group->readyCheckAllResponded())
        {
            group->readyCheckStop();

            SmsgRaidReadyCheckCompleted completedPacket(groupGuid);
            PacketBroadcast::sendFromGroup(*group, completedPacket);
        }
        return;
    }

    // the answer goes to the leader and its assistant
    uint32_t leaderGuid = 0;
    uint32_t assistantGuid = 0;

    group->Lock();
    if (CachedCharacterInfo const* leader = group->GetLeader())
        leaderGuid = leader->guid;
    if (CachedCharacterInfo const* assistant = group->GetAssistantLeader())
        assistantGuid = assistant->guid;
    group->Unlock();

    MsgRaidReadyCheckConfirm confirmPacket(bot.getGuid(), 1);
    for (const uint32_t guidLow : { leaderGuid, assistantGuid })
    {
        Player* receiver = guidLow != 0 ? sObjectMgr.getPlayer(guidLow) : nullptr;
        if (receiver != nullptr && receiver->getSession() != nullptr)
            receiver->getSession()->sendManagedPacket(confirmPacket);
    }
}

void BotSocial::answerRoleCheck(Player& bot, BotState& state, SocialRequest const& request)
{
    Group* group = bot.getGroup();
    if (group == nullptr)
        return;

    SocialState& social = state.social;

    // a role a player took is not taken by a bot again
    if (social.stage == SocialStage::Following)
    {
        social.playerRoles = static_cast<uint8_t>(request.value & (ROLE_TANK | ROLE_HEALER));
        social.groupTimer = GroupLookTime;
        applyRoles(bot, state);
    }

    uint8_t roles = ROLE_DAMAGE;
    if (state.combatRole == CombatRole::Tank)
        roles = ROLE_TANK;
    else if (state.combatRole == CombatRole::Healer)
        roles = ROLE_HEALER;

    // What the role window of the client does. The dungeons the bot is too low or too high
    // for are locked first, the finder picks among the others.
    sLfgMgr.InitializeLockedDungeons(&bot);
    sLfgMgr.UpdateRoleCheck(group->GetID(), bot.getGuid(), roles);
}

void BotSocial::answerSummon(Player& bot, BotState& state, SocialRequest const& request) const
{
    SocialState& social = state.social;

    // only a member of the group it is in takes the bot away from where it is
    Group const* group = bot.getGroup();
    Player* summoner = sObjectMgr.getPlayer(request.senderGuid);
    if (social.stage != SocialStage::Following || group == nullptr || summoner == nullptr || summoner->getGroup() != group)
        return;

    // like the handler of the answer: nobody is summoned out of a fight
    if (bot.isInCombat() || !bot.isAlive() || bot.isOnTaxi() || bot.GetTransport() != nullptr)
        return;

    sBotMgr.setSitting(bot, state, false);
    sBotMgr.setMounted(bot, state, false);

    BaseMap const* baseMap = sMapMgr.findBaseMap(request.mapId);
    const bool intoInstance = baseMap != nullptr && !baseMap->isWorldMap();

    social.followTimer = FollowRetry;
    sBotMgr.queueTeleport(bot, request.mapId, request.instanceId, request.position, intoInstance);
}

void BotSocial::answerProposal(Player& bot, BotState& state, uint32_t thinkTime) const
{
    SocialState& social = state.social;

    // the leader queued the group in the dungeon finder and a group is offered
    const uint32_t proposal = state.finderProposal.load();
    if (proposal == 0 || proposal == state.finderAnswered)
        return;

    if (social.proposalSeen != proposal)
    {
        social.proposalSeen = proposal;
        social.proposalIn = 1500 + Util::getRandomUInt(2500);
        return;
    }

    if (social.proposalIn > thinkTime)
    {
        social.proposalIn -= thinkTime;
        return;
    }

    // what the accept button of the offer does
    state.finderAnswered = proposal;
    social.proposalIn = 0;
    sLfgMgr.UpdateProposal(proposal, bot.getGuid(), true);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread of the bot: in the group of a player

bool BotSocial::isWithPlayer(BotState const& state)
{
    return state.social.stage == SocialStage::Following;
}

void BotSocial::begin(Player& bot, BotState& state, uint32_t inviterGuid)
{
    SocialState& social = state.social;

    social.stage = SocialStage::Following;
    social.inviterGuid = inviterGuid;
    social.playerGuid = 0;
    social.staying = false;
    social.attackGuid = 0;
    social.lootUntil = 0;
    social.playerRoles = 0;
    social.forcedRole.store(0, std::memory_order_relaxed);
    social.groupTimer = GroupLookTime;
    social.scanTimer = 0;
    social.seatTimer = SeatTouchTime;
    social.awayTime = 0;
    social.arrivedTime = 0;
    social.followTimer = 0;
    social.apartTime = 0;
    social.exitTimer = 0;

    // up from where it sits, and whatever way it was on ends here: it goes where the player goes
    sBotMgr.setSitting(bot, state, false);
    state.eating = false;
    state.idleTimer = 0;
    state.home = bot.GetPosition();
    state.hasHome = true;
    state.roleTimer = 0;

    touchSeat(bot.getGuidLow());
    applyRoles(bot, state);

    // says hello when it has come in, not in the same moment
    if (inviterGuid != 0 && Util::getRandomUInt(99) < GreetPercent)
    {
        SocialRequest request;
        request.type = SocialRequestType::PartyLine;
        request.senderGuid = inviterGuid;
        request.value = static_cast<uint32_t>(PartyLine::Greeting);
        push(state, std::move(request), 2000 + Util::getRandomUInt(3000));
    }
}

void BotSocial::backToPlan(BotState& state) const
{
    // from where it stands to the place of its plan, like after its first login
    state.travel = TravelState{};
    state.homeTimer = 0;
    state.hasHome = false;
}

void BotSocial::leave(Player& bot, BotState& state)
{
    SocialState& social = state.social;

    if (Group* group = bot.getGroup())
    {
        if (social.stage == SocialStage::Following)
            sBotHuman.say(bot, state, PartyLine::Farewell, 100);

        // The core keeps a group of the dungeon finder when its last member has left. The
        // last one out takes the group along.
        const bool isFinderGroup = group->isLFGGroup();
        if (isFinderGroup && group->MemberCount() <= 1)
        {
            sLfgMgr.RemoveGroupData(group->GetID());
            group->m_disbandOnNoMembers = true;
        }

        // what leaving a party does for a player (a group of a battleground is left with it)
        if (!group->isBGGroup())
            group->RemovePlayer(bot.getPlayerInfo());
    }

    // the queue of the dungeon finder the group was in, or its dungeon
    sLfgMgr.RemovePlayerData(bot.getGuid());

    dropSeat(bot.getGuidLow());
    sBotMgr.setMounted(bot, state, false);

    social.stage = SocialStage::None;
    social.playerGuid = 0;
    social.inviterGuid = 0;
    social.staying = false;
    social.attackGuid = 0;
    social.lootUntil = 0;
    social.playerRoles = 0;
    social.forcedRole.store(0, std::memory_order_relaxed);
    social.awayTime = 0;
    social.arrivedTime = 0;
    social.apartTime = 0;
    social.checkTimer = GroupCheckTime;

    state.partyGuids.clear();
    state.healerGuids.clear();
    state.tankGuid = 0;
    state.escortGuid = 0;
    state.countsForGroup = false;
    state.roleTimer = 0;

    // left in a dungeon: out of it first
    if (!onContinent(bot))
    {
        social.stage = SocialStage::Leaving;
        social.exitTimer = 0;
        return;
    }

    backToPlan(state);
}

bool BotSocial::stepLeaving(Player& bot, BotState& state, uint32_t thinkTime)
{
    SocialState& social = state.social;

    if (onContinent(bot))
    {
        social.stage = SocialStage::None;
        backToPlan(state);
        return false;
    }

    // what attacks it is fought first, nobody leaves a map in a fight
    if (bot.isInCombat() && sBotMgr.grindStep(bot, state, false, true))
        return true;

    countDown(social.exitTimer, thinkTime);
    if (social.exitTimer == 0)
    {
        social.exitTimer = ExitRetry;
        sBotMgr.queueTeleport(bot, state.plan.homeMap, 0, state.plan.home, false);
    }

    return true;
}

void BotSocial::lookAtGroup(Player& bot, BotState& state)
{
    // A bot that hunts alone or stands in a city has no group of its own. When it is in
    // one, it was with a player when the server stopped: with a player of the group online
    // it goes on, else it leaves the group.
    if (state.plan.role != Role::Solo && state.plan.role != Role::City)
        return;

    if (state.finderStage != 0 || state.finderLeaving)
        return;

    Group* group = bot.getGroup();
    if (group == nullptr || group->isLFGGroup() || group->isBGGroup())
        return;

    SocialState& social = state.social;

    if (worldConfig.bots.socialAcceptInvites)
    {
        begin(bot, state, 0);
        if (social.playerGuid != 0)
            return;
    }

    leave(bot, state);
}

void BotSocial::applyRoles(Player& bot, BotState& state) const
{
    SocialState& social = state.social;

    state.partyGuids.clear();
    state.healerGuids.clear();
    state.tankGuid = 0;
    state.escortGuid = 0;
    state.countsForGroup = false;
    state.combatRole = CombatRole::Damage;
    social.playerGuid = 0;

    Group* group = bot.getGroup();
    if (group == nullptr)
        return;

    struct Member
    {
        uint32_t guidLow;
        uint64_t guid;
        uint8_t playerClass;
        bool isBot;
        bool isInWorld;
        uint8_t role;       // 0: not decided, else Bots::CombatRole + 1
    };
    thread_local std::vector<Member> s_members;
    thread_local std::vector<uint32_t> s_guids;
    s_members.clear();
    s_guids.clear();

    uint32_t leaderGuid = 0;

    group->Lock();
    for (uint32_t i = 0; i < group->GetSubGroupCount(); ++i)
    {
        if (SubGroup const* subGroup = group->GetSubGroup(i))
        {
            for (CachedCharacterInfo const* info : subGroup->getGroupMembers())
            {
                if (info != nullptr)
                    s_guids.push_back(info->guid);
            }
        }
    }

    if (CachedCharacterInfo const* leader = group->GetLeader())
        leaderGuid = leader->guid;

    const bool isFinderGroup = group->isLFGGroup();
    group->Unlock();

    // The members that are logged in. They can be on any map: only their session, their
    // class, their role and their guid are read. The lowest guid that can do it gets a role
    // nobody has, so every bot of the group comes to the same result on its own.
    const uint32_t ownGuid = bot.getGuidLow();
    const uint8_t tankRole = roleValue(CombatRole::Tank);
    const uint8_t healerRole = roleValue(CombatRole::Healer);
    const uint8_t damageRole = roleValue(CombatRole::Damage);

    for (const uint32_t guidLow : s_guids)
    {
        const bool isSelf = guidLow == ownGuid;
        Player* member = isSelf ? &bot : sObjectMgr.getPlayer(guidLow);
        WorldSession* session = member != nullptr ? member->getSession() : nullptr;
        if (session == nullptr)
            continue;

        BotState const* memberState = isSelf ? &state : session->getBotState();
        const bool isBot = memberState != nullptr;

        // A player counts as damage dealer unless the dungeon finder knows another role of
        // it. In a group of the finder every member has the role the finder gave it.
        uint8_t role = 0;
        if (!isBot || isFinderGroup)
        {
            const uint8_t finderRoles = member->retRoles();
            if ((finderRoles & ROLE_TANK) != 0)
                role = tankRole;
            else if ((finderRoles & ROLE_HEALER) != 0)
                role = healerRole;
            else if (!isBot || (finderRoles & ROLE_DAMAGE) != 0)
                role = damageRole;
        }

        // the role a player gave the bot by whisper
        if (isBot && role == 0)
            role = memberState->social.forcedRole.load(std::memory_order_relaxed);

        s_members.push_back({ guidLow, member->getGuid(), member->getClass(), isBot, member->IsInWorld(), role });

        if (s_members.size() >= MAX_GROUP_SIZE_RAID)
            break;
    }

    std::sort(s_members.begin(), s_members.end(), [](Member const& left, Member const& right) { return left.guidLow < right.guidLow; });

    bool hasTank = (social.playerRoles & ROLE_TANK) != 0;
    bool hasHealer = (social.playerRoles & ROLE_HEALER) != 0;
    for (const Member& member : s_members)
    {
        if (member.role == tankRole)
            hasTank = true;
        else if (member.role == healerRole)
            hasHealer = true;
    }

    if (!hasTank)
    {
        for (Member& member : s_members)
        {
            if (member.isBot && member.role == 0 && Bots::canTank(member.playerClass))
            {
                member.role = tankRole;
                break;
            }
        }
    }

    if (!hasHealer)
    {
        for (Member& member : s_members)
        {
            if (member.isBot && member.role == 0 && Bots::canHeal(member.playerClass))
            {
                member.role = healerRole;
                break;
            }
        }
    }

    // the tank the others leave the first hit to: a player before a bot
    Member const* tank = nullptr;
    for (const Member& member : s_members)
    {
        if (member.role == tankRole && (tank == nullptr || (tank->isBot && !member.isBot)))
            tank = &member;
    }

    if (tank != nullptr && tank->guidLow != ownGuid && tank->isInWorld)
        state.tankGuid = tank->guid;

    // the player the bot follows: the leader, else who invited it, else any player
    Member const* followed = nullptr;
    uint32_t lowestBot = 0;
    for (const Member& member : s_members)
    {
        if (member.isBot)
        {
            if (lowestBot == 0)
                lowestBot = member.guidLow;
        }
        else if (member.guidLow == leaderGuid)
        {
            followed = &member;
        }
        else if (member.guidLow == social.inviterGuid)
        {
            if (followed == nullptr || followed->guidLow != leaderGuid)
                followed = &member;
        }
        else if (followed == nullptr)
        {
            followed = &member;
        }

        if (member.guidLow == ownGuid)
        {
            if (member.role == tankRole)
                state.combatRole = CombatRole::Tank;
            else if (member.role == healerRole)
                state.combatRole = CombatRole::Healer;
            continue;
        }

        if (!member.isInWorld)
            continue;

        state.partyGuids.push_back(member.guid);
        if (member.role == healerRole)
            state.healerGuids.push_back(member.guid);
    }

    state.countsForGroup = lowestBot == ownGuid;

    if (followed != nullptr)
    {
        social.playerGuid = followed->guidLow;
        state.escortGuid = followed->guid;
    }
}

Player* BotSocial::followedPlayer(Player& bot, SocialState const& social, Group const* group) const
{
    if (social.playerGuid == 0)
        return nullptr;

    // online, a player, and still in the group of the bot
    Player* player = sObjectMgr.getPlayer(social.playerGuid);
    if (player == nullptr || player == &bot || player->getGroup() != group)
        return nullptr;

    WorldSession const* session = player->getSession();
    return session != nullptr && !session->isBot() ? player : nullptr;
}

bool BotSocial::step(Player& bot, BotState& state, uint32_t thinkTime)
{
    SocialState& social = state.social;

    if (social.stage == SocialStage::None)
    {
        // nothing of this is looked at in every decision
        if (social.checkTimer > thinkTime)
        {
            social.checkTimer -= thinkTime;
            return false;
        }

        social.checkTimer = GroupCheckTime + Util::getRandomUInt(30000);
        lookAtGroup(bot, state);
        return social.stage != SocialStage::None;
    }

    if (social.stage == SocialStage::Leaving)
        return stepLeaving(bot, state, thinkTime);

    countDown(social.groupTimer, thinkTime);
    countDown(social.scanTimer, thinkTime);
    countDown(social.seatTimer, thinkTime);
    countDown(social.followTimer, thinkTime);

    if (social.seatTimer == 0)
    {
        social.seatTimer = SeatTouchTime;
        touchSeat(bot.getGuidLow());
    }

    // removed from the group, or the group is gone
    Group const* group = bot.getGroup();
    if (group == nullptr)
    {
        leave(bot, state);
        return true;
    }

    if (social.groupTimer == 0)
    {
        social.groupTimer = GroupLookTime;
        applyRoles(bot, state);
    }

    Player* player = followedPlayer(bot, social, group);
    if (player == nullptr)
    {
        // the player has left or logged out: another player of the group, when there is one
        social.groupTimer = GroupLookTime;
        applyRoles(bot, state);

        player = followedPlayer(bot, social, group);
        if (player == nullptr)
        {
            leave(bot, state);
            return true;
        }
    }

    answerProposal(bot, state, thinkTime);

    // The player is on another map or between two maps. It is read from another thread
    // here: where it is, nothing else.
    if (!player->IsInWorld() || player->getWorldMap() != bot.getWorldMap())
    {
        followToMap(bot, state, *player, thinkTime);
        return true;
    }

    social.awayTime = 0;
    social.arrivedTime = 0;

    pickTarget(bot, state, *player, thinkTime);

    // the fight, the loot of what it killed
    if (sBotMgr.grindStep(bot, state, false, true))
    {
        social.apartTime = 0;
        return true;
    }

    // told to loot: the corpses around it, one after the other
    if (social.lootUntil != 0)
    {
        if (static_cast<int32_t>(social.lootUntil - Util::getMSTime()) <= 0)
        {
            social.lootUntil = 0;
        }
        else if (state.lootGuid == 0 && !bot.isInCombat())
        {
            pickCorpse(bot, state);
            if (state.lootGuid != 0)
                return true;
        }
    }

    if (social.staying)
        return true;

    // in the air or on a ship: the bot waits where it is and comes after the player later
    if (player->isOnTaxi() || player->IsFlying() || player->GetTransport() != nullptr)
        return true;

    // rides when the player rides
    sBotMgr.setMounted(bot, state, player->isMounted());

    const float distance = bot.CalcDistance(player);
    if (distance > FarRange)
    {
        // it does not get there on foot: put next to the player
        social.apartTime += thinkTime;
        if (distance > CatchUpRange || social.apartTime >= ApartLimit)
        {
            social.apartTime = 0;
            if (player->isAlive())
                bot.teleport(player->GetPosition(), bot.getWorldMap());
            return true;
        }
    }
    else
    {
        social.apartTime = 0;
    }

    const float followDistance = worldConfig.bots.socialFollowDistance;
    if (distance > followDistance + 3.0f)
        sBotMgr.moveNear(bot, state, *player, followDistance);

    return true;
}

void BotSocial::followToMap(Player& bot, BotState& state, Player& player, uint32_t thinkTime)
{
    SocialState& social = state.social;

    // somewhere the bot does not get to for too long: back to its own life
    social.awayTime += thinkTime;
    if (social.awayTime >= worldConfig.bots.socialLeaveAfterMinutes * 60000)
    {
        leave(bot, state);
        return;
    }

    // what attacks it is fought first, nobody leaves a map in a fight
    if (bot.isInCombat() && sBotMgr.grindStep(bot, state, false, true))
    {
        social.arrivedTime = 0;
        return;
    }

    // The player has arrived when it stands in its new world: not between two maps, not in
    // the air, not on a ship. Nobody is followed into a battleground, and a player that
    // died and walks back is waited for.
    if (!player.IsInWorld() || player.isTransferPending() || !player.isAlive() || player.isOnTaxi() || player.GetTransport() != nullptr
        || player.getBattleground() != nullptr)
    {
        social.arrivedTime = 0;
        return;
    }

    social.arrivedTime += thinkTime;
    if (social.arrivedTime < ArriveTime || social.followTimer != 0)
        return;

    if (bot.isInCombat() || bot.isOnTaxi() || bot.GetTransport() != nullptr)
        return;

    social.followTimer = FollowRetry;

    sBotMgr.setSitting(bot, state, false);
    state.eating = false;
    sBotMgr.setMounted(bot, state, false);

    const uint32_t mapId = player.GetMapId();
    const int32_t instanceId = player.GetInstanceID();

    BaseMap const* baseMap = sMapMgr.findBaseMap(mapId);
    const bool intoInstance = baseMap != nullptr && !baseMap->isWorldMap();

    // the map takes the bot there before its next update, like through a portal
    sBotMgr.queueTeleport(bot, mapId, instanceId > 0 ? static_cast<uint32_t>(instanceId) : 0, player.GetPosition(), intoInstance);
}

void BotSocial::pickTarget(Player& bot, BotState& state, Player& player, uint32_t /*thinkTime*/) const
{
    SocialState& social = state.social;

    const auto isAttackable = [&bot](Unit* target)
    {
        return target != nullptr && target->isAlive() && bot.isValidAttackableTarget(target) && bot.CalcDistance(target) < worldConfig.bots.leashRange;
    };

    const auto switchTo = [&bot, &state](uint64_t guid)
    {
        if (state.targetGuid == guid)
            return;

        if (state.targetGuid != 0)
            bot.eventAttackStop();

        state.targetGuid = guid;
    };

    // what the player told it to attack, until that is dead or gone
    if (social.attackGuid != 0)
    {
        if (isAttackable(bot.getWorldMapUnit(social.attackGuid)))
        {
            switchTo(social.attackGuid);
            return;
        }

        social.attackGuid = 0;
    }

    // What the player fights. A creature that does not fight yet is left alone: the bot
    // does not start a fight. A tank that holds something keeps it.
    if (player.isAlive() && player.isInCombat() && (state.combatRole != CombatRole::Tank || state.targetGuid == 0))
    {
        const uint64_t playerTarget = player.getTargetGuid();
        if (playerTarget != 0 && playerTarget != state.targetGuid)
        {
            Unit* target = bot.getWorldMapUnit(playerTarget);
            if (isAttackable(target) && target->isInCombat())
                switchTo(playerTarget);
        }
    }

    // what attacks the group, when somebody of it fights
    if (state.targetGuid == 0 && social.scanTimer == 0 && (bot.isInCombat() || player.isInCombat()))
    {
        social.scanTimer = ScanTime;
        if (Unit const* attacker = sBotMgr.findGroupTarget(bot, state))
            state.targetGuid = attacker->getGuid();
    }
}

void BotSocial::pickCorpse(Player& bot, BotState& state) const
{
    thread_local std::vector<Creature*> s_corpses;
    s_corpses.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), CorpseRange, s_corpses);

    Creature* nearest = nullptr;
    float nearestDistance = 0.0f;
    for (Creature* creature : s_corpses)
    {
        if (creature == nullptr || !creature->IsInWorld() || creature->isAlive() || !creature->HasLootForPlayer(&bot))
            continue;

        const float distance = bot.CalcDistance(creature);
        if (nearest == nullptr || distance < nearestDistance)
        {
            nearest = creature;
            nearestDistance = distance;
        }
    }

    // the loot code of the bot walks there and takes what the rules of the group give it
    if (nearest != nullptr)
    {
        state.lootGuid = nearest->getGuid();
        state.lootTimer = 15000;
    }
}

bool BotSocial::handleDeath(Player& bot, BotState const& state) const
{
    SocialState const& social = state.social;
    if (social.stage != SocialStage::Following)
        return false;

    // A resurrection is offered: taken, like with the accept button of a client. It can
    // move the bot to its caster, so the map does it before its next update.
    if (bot.getResurrecterGuid() != 0)
    {
        WorldMap* map = bot.getWorldMap();
        const uint32_t guidLow = bot.getGuidLow();
        map->queueMapTask([map, guidLow]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isAlive() || player->getResurrecterGuid() == 0)
                return;

            player->resurrect();
            player->setMoveRoot(false);

            if (BotState* botState = player->getSession() != nullptr ? player->getSession()->getBotState() : nullptr)
                sBotHuman.say(*player, *botState, PartyLine::Thanks, 80);
        });
        return true;
    }

    // its body stays next to the player for a while: the player may bring it back
    if (bot.getDeathState() != JUST_DIED || state.deadTimer >= ReleaseWait || social.playerGuid == 0)
        return false;

    Player* player = sObjectMgr.getPlayer(social.playerGuid);
    return player != nullptr && player->IsInWorld() && player->getWorldMap() == bot.getWorldMap() && bot.CalcDistance(player) < ReleaseRange;
}
