/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotHuman.hpp"
#include "BotMgr.hpp"

#include "Chat/ChatDefines.hpp"
#include "Management/Group.h"
#include "Management/ObjectMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/UnitDefines.hpp"
#include "Server/PacketBroadcast.hpp"
#include "Server/Packets/SmsgEmote.h"
#include "Server/Packets/SmsgMessageChat.h"
#include "Server/Packets/SmsgTextEmote.h"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"
#include "Utilities/Util.hpp"
#include "WoWGuid.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string_view>
#include <vector>

using namespace Bots;
using namespace AscEmu::Packets;

namespace
{
    constexpr uint32_t DanceTime = 8000;            // ms a bot dances with a player
    constexpr uint32_t QuietTime = 20000;           // ms between two lines of a bot in its group
    constexpr uint32_t BreakHealth = 80;            // percent of health a bot has before it takes a break

    void showAnimation(Player& bot, uint32_t animation)
    {
        if (!WoW::isServerExpansionAtLeast(WoW::Expansion::_Cata))
        {
            SmsgEmote emotePacket(animation, bot.getGuid());
            PacketBroadcast::sendToSet(bot, emotePacket, true);
        }
        else if (animation != 0)
        {
            bot.emote(static_cast<EmoteType>(animation));
        }
    }

    void showText(Player& bot, std::string const& targetName, uint64_t targetGuid, uint32_t textEmote)
    {
        SmsgTextEmote textPacket(static_cast<uint32_t>(targetName.length()) + 1, targetName, textEmote, bot.getGuid(), 0, targetGuid);
        PacketBroadcast::sendToSet(bot, textPacket, true);
    }

    // emotes by the number the client has for them (EmotesText)
    enum TextEmote : uint32_t
    {
        TextBlush = 12,
        TextBow = 17,
        TextBye = 19,
        TextCheer = 21,
        TextCurtsey = 33,
        TextDance = 34,
        TextFlex = 41,
        TextGrin = 49,
        TextHello = 55,
        TextHug = 56,
        TextKiss = 58,
        TextLaugh = 60,
        TextRude = 77,
        TextSalute = 78,
        TextSigh = 85,
        TextThank = 97,
        TextWave = 101,
        TextSmile = 163,
        TextWelcome = 453
    };

    /// wrap-safe: `now` has reached or passed `time`
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    uint32_t stamp(uint32_t time)
    {
        return std::max<uint32_t>(time, 1);
    }

    /// a number between the two, whatever their order
    uint32_t between(uint32_t low, uint32_t high)
    {
        return high > low ? low + Util::getRandomUInt(high - low) : low;
    }

    /// half an interval to one and a half of it, in ms
    uint32_t nextBreakIn()
    {
        const uint32_t every = worldConfig.bots.humanBreakMinutes * 60000;
        return between(every / 2, every / 2 * 3);
    }

    bool isOutside(Player& bot)
    {
        WorldMap* map = bot.getWorldMap();
        return map != nullptr && map->getBaseMap() != nullptr && map->getBaseMap()->isWorldMap();
    }

    std::vector<std::string> const& linesOf(PartyLine line)
    {
        switch (line)
        {
            case PartyLine::Greeting:
                return worldConfig.bots.humanGreetings;
            case PartyLine::Farewell:
                return worldConfig.bots.humanFarewells;
            case PartyLine::Thanks:
                return worldConfig.bots.humanThanks;
            default:
                return worldConfig.bots.humanWelcomes;
        }
    }

    template <size_t Count>
    bool isOneOf(std::string const& text, std::array<std::string_view, Count> const& words)
    {
        return std::find(words.begin(), words.end(), text) != words.end();
    }

    void stopDancing(Player& bot, HumanState& human)
    {
        if (!human.isDancing)
            return;

        human.isDancing = false;
        bot.setEmoteState(EMOTE_ONESHOT_NONE);
    }
}

BotHuman& BotHuman::getInstance()
{
    static BotHuman mInstance;
    return mInstance;
}

bool BotHuman::pauseStep(Player& bot, BotState& state)
{
    HumanState& human = state.human;
    const uint32_t now = Util::getMSTime();

    if (bot.isInCombat() || state.targetGuid != 0)
    {
        human.hasFought = true;
        human.pauseUntil = 0;
        stopDancing(bot, human);
        return false;
    }

    // A group in a dungeon has its own pace, and who heals others does not let them wait.
    if (human.hasFought)
    {
        human.hasFought = false;
        const bool isNeeded = state.combatRole == CombatRole::Healer && !state.partyGuids.empty();
        if (worldConfig.bots.humanEnabled && worldConfig.bots.humanPauseMax != 0 && !isNeeded && isOutside(bot))
            human.pauseUntil = stamp(now + between(worldConfig.bots.humanPauseMin, worldConfig.bots.humanPauseMax));
    }

    if (human.pauseUntil == 0)
        return false;

    if (!isReached(now, human.pauseUntil))
        return true;

    human.pauseUntil = 0;
    stopDancing(bot, human);
    return false;
}

bool BotHuman::breakStep(Player& bot, BotState& state)
{
    HumanState& human = state.human;
    if (!worldConfig.bots.humanEnabled || worldConfig.bots.humanBreakMinutes == 0)
        return false;

    const uint32_t now = Util::getMSTime();

    // a break is for one that has nothing else to do: not on its way, not in a fight, not in a group
    const bool mayRest = !bot.isInCombat() && state.targetGuid == 0 && state.lootGuid == 0 && state.errand == 0 && !state.travelling && !state.mounted
        && state.finderStage == 0 && bot.getGroup() == nullptr && !bot.isInWater() && bot.getHealthPct() > BreakHealth && isOutside(bot);

    if (human.breakUntil != 0)
    {
        if (mayRest && !isReached(now, human.breakUntil))
            return true;

        human.breakUntil = 0;
        human.nextBreakAt = stamp(now + nextBreakIn());
        return false;
    }

    if (human.nextBreakAt == 0)
    {
        human.nextBreakAt = stamp(now + nextBreakIn());
        return false;
    }

    if (!mayRest || bot.isCastingSpell() || !isReached(now, human.nextBreakAt))
        return false;

    const uint32_t length = between(worldConfig.bots.humanBreakMinSeconds, worldConfig.bots.humanBreakMaxSeconds) * 1000;
    human.breakUntil = stamp(now + length);
    ++m_breaks;

    if (!bot.movespline->Finalized())
        bot.stopMoving();

    // (one that sits gets up when idleTimer has run down, see updateRealistic())
    if (Util::getRandomUInt(1) == 0)
    {
        state.idleTimer = length;
        sBotMgr.setSitting(bot, state, true);
    }

    return true;
}

uint32_t BotHuman::answerTo(uint32_t textEmote)
{
    switch (textEmote)
    {
        case TextWave:
        case TextHello:
            return Util::getRandomUInt(1) == 0 ? TextWave : TextHello;
        case TextBow:
        case TextCurtsey:
            return TextBow;
        case TextBye:
        case TextSalute:
        case TextDance:
        case TextHug:
        case TextCheer:
        case TextSmile:
            return textEmote;
        case TextKiss:
            return TextBlush;
        case TextThank:
            return TextWelcome;
        case TextLaugh:
            return TextGrin;
        case TextFlex:
            return TextLaugh;
        case TextRude:
            return TextSigh;
        default:
            return 0;
    }
}

bool BotHuman::showEmote(Player& bot, std::string const& targetName, uint64_t targetGuid, uint32_t textEmote)
{
    const auto* entry = sEmotesTextStore.lookupEntry(textEmote);
    if (entry == nullptr)
        return false;

    // (not one that lasts: nobody would end it)
    if (entry->textId[0] != EMOTE_STATE_DANCE)
        showAnimation(bot, entry->textId[0]);

    showText(bot, targetName, targetGuid, textEmote);
    return true;
}

void BotHuman::emoteBack(Player& bot, BotState& state, Player& player, uint32_t textEmote)
{
    // not with a sword in the hand
    if (!bot.isAlive() || bot.isInCombat() || bot.getWorldMap() != player.getWorldMap())
        return;

    // (a client older than one of them does not have it)
    const auto* entry = sEmotesTextStore.lookupEntry(textEmote);
    if (entry == nullptr)
        return;

    const bool isStanding = bot.movespline->Finalized() && !state.sitting && !state.mounted;
    if (isStanding)
        bot.setFacing(bot.getAbsoluteAngle(&player));

    // what the handler of the emote of a client sends
    const uint32_t animation = entry->textId[0];
    if (animation == EMOTE_STATE_DANCE)
    {
        // it stands still for a while, pauseStep() ends it
        if (isStanding)
        {
            bot.setEmoteState(animation);
            state.human.isDancing = true;
            state.human.pauseUntil = stamp(Util::getMSTime() + DanceTime);
        }
    }
    else
    {
        showAnimation(bot, animation);
    }

    showText(bot, player.getName(), player.getGuid(), textEmote);
    ++m_emotes;
}

void BotHuman::say(Player& bot, BotState& state, PartyLine line, uint32_t percent)
{
    HumanState& human = state.human;
    const uint32_t now = Util::getMSTime();
    if (!worldConfig.bots.humanEnabled || !worldConfig.bots.humanPartyChat || (human.quietUntil != 0 && !isReached(now, human.quietUntil)))
        return;

    std::vector<std::string> const& lines = linesOf(line);
    Group* group = bot.getGroup();
    if (lines.empty() || group == nullptr || Util::getRandomUInt(99) >= percent)
        return;

    std::string const& text = lines[Util::getRandomUInt(static_cast<uint32_t>(lines.size()) - 1)];
    const uint64_t groupGuid = WoWGuid(group->GetID(), 0, HIGHGUID_TYPE_GROUP).getRawGuid();
    SmsgMessageChat messagePacket(CHAT_MSG_PARTY, LANG_UNIVERSAL, 0, text, bot.getGuid(), "", 0, "", 0, groupGuid);

    // only who has a client reads it
    bool isRead = false;
    group->Lock();
    if (auto* const subGroup = group->GetSubGroup(bot.getSubGroupSlot()))
    {
        for (auto* const member : subGroup->getGroupMembers())
        {
            Player* player = member != nullptr ? sObjectMgr.getPlayer(member->guid) : nullptr;
            WorldSession* session = player != nullptr ? player->getSession() : nullptr;
            if (session == nullptr || session->isBot())
                continue;

            session->sendManagedPacket(messagePacket);
            isRead = true;
        }
    }
    group->Unlock();

    if (isRead)
    {
        human.quietUntil = stamp(now + QuietTime);
        ++m_partyLines;
    }
}

bool BotHuman::findAnswer(std::string const& text, PartyLine& line)
{
    static constexpr std::array<std::string_view, 9> Greetings = { "hi", "hey", "hello", "hallo", "hi all", "hey all", "hello all", "heya", "yo" };
    static constexpr std::array<std::string_view, 7> Thanks = { "ty", "thx", "thanks", "thank you", "danke", "ty all", "thanks all" };

    std::string word;
    for (const char character : text)
        word.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(character))));

    while (!word.empty() && (word.back() == '!' || word.back() == '.' || word.back() == ' '))
        word.pop_back();

    if (isOneOf(word, Greetings))
    {
        line = PartyLine::Greeting;
        return true;
    }

    if (isOneOf(word, Thanks))
    {
        line = PartyLine::Welcome;
        return true;
    }

    return false;
}

HumanTotals BotHuman::getTotals() const
{
    HumanTotals totals;
    totals.breaks = m_breaks.load();
    totals.emotes = m_emotes.load();
    totals.partyLines = m_partyLines.load();
    return totals;
}
