/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

class Player;
class Group;
struct LfgRoleCheck;

//////////////////////////////////////////////////////////////////////////////////////////
// The test bots and the players
//
// A player can play together with the bots. A bot that hunts alone or stands in a city
// accepts the group invitation of a player when it is free. In the group it follows the
// player, rides when the player rides, fights what the player fights and what attacks the
// group, takes the role the group lacks, heals, buffs and resurrects the members and loots.
// It comes after the player to another map once the player has arrived there. It leaves
// the group when it is removed, when no player of the group is online any more, or when the
// player has been somewhere else for too long, and goes back to what its plan says.
//
// The player of its group gives it orders by whisper: follow, stay, attack, tank, heal,
// dps, loot, leave, help.
//
// Everything else a player can ask of a bot gets the answer of a polite player, so that
// nothing waits for ever on the client of the player: a duel, a trade, a guild invitation
// and a guild charter are declined, a ready check and the role check and the proposal of
// the dungeon finder are answered, a summon and a resurrection are accepted.
//
// What a player asks arrives on the thread of that player. There it is only written into
// the inbox of the bot (a small list behind a mutex, and a flag). The bot reads its inbox
// in its own update, on the thread of its map, and acts there: the same context in which
// the packet handlers of a player change a group.

namespace Bots
{
    struct BotState;

    enum class SocialStage : uint8_t
    {
        None,       // lives by its plan
        Following,  // in the group of a player
        Leaving     // out of the group, on the way out of the dungeon it was left in
    };

    enum class SocialRequestType : uint8_t
    {
        GroupInvite,
        Command,        // a whisper of a player of its group
        Chat,           // a whisper of somebody else
        Duel,
        Trade,
        GuildInvite,
        Charter,
        ReadyCheck,
        RoleCheck,
        Summon,
        Emote,          // somebody did an emote at it, `value`: the one it answers with
        PartyLine       // a line in its group, `value`: Bots::PartyLine
    };

    /// something a player asked of a bot
    struct SocialRequest
    {
        SocialRequestType type = SocialRequestType::Chat;
        uint32_t senderGuid = 0;            // low guid of who asked
        uint32_t value = 0;
        uint32_t dueAt = 0;                 // ms time at which the bot answers
        uint32_t mapId = 0;                 // a summon: where to
        uint32_t instanceId = 0;
        LocationVector position;
        std::string text;                   // a whisper
    };

    /// what a bot remembers of the players around it, part of its state
    struct SocialState
    {
        // written by the thread of the player who asks
        std::atomic<bool> hasRequests = false;  // something is in the inbox
        std::mutex inboxMutex;                  // inbox. Leaf.
        std::vector<SocialRequest> inbox;

        // read by the other bots of the group
        std::atomic<uint8_t> forcedRole = 0;    // the role a player gave it, 0: none, else Bots::CombatRole + 1

        // everything below: the thread of the map of the bot
        std::vector<SocialRequest> pending;     // taken out of the inbox, not answered yet
        SocialStage stage = SocialStage::None;
        uint32_t playerGuid = 0;            // low guid of the player it follows
        uint32_t inviterGuid = 0;           // low guid of the player who invited it
        bool staying = false;               // told to stay where it is
        uint64_t attackGuid = 0;            // told to attack this
        uint32_t lootUntil = 0;             // told to loot: ms time until which it looks for corpses, 0: not told
        uint8_t playerRoles = 0;            // roles of the dungeon finder that players of the group took
        uint32_t groupTimer = 0;            // ms until the next look at the group
        uint32_t scanTimer = 0;             // ms until the next look for what attacks the group
        uint32_t seatTimer = 0;             // ms until the manager is told again that the bot is with a player
        uint32_t checkTimer = 0;            // ms until a bot without a player looks at the group it is in
        uint32_t awayTime = 0;              // ms the player has not been on the map of the bot
        uint32_t arrivedTime = 0;           // ms the player has been standing on another map
        uint32_t followTimer = 0;           // ms until it may go after the player to another map again
        uint32_t apartTime = 0;             // ms it has been too far from the player
        uint32_t exitTimer = 0;             // ms until it asks for the way out of a dungeon again
        uint32_t proposalSeen = 0;          // the offer of the dungeon finder it is about to answer
        uint32_t proposalIn = 0;            // ms until it does
    };

    struct SocialTotals
    {
        uint64_t invitesAccepted = 0;       // group invitations of players the bots accepted
        uint64_t invitesDeclined = 0;       // ... and declined
        uint64_t commands = 0;              // whispered orders the bots followed
    };

    class BotSocial
    {
    private:
        BotSocial() = default;
        ~BotSocial() = default;

    public:
        static BotSocial& getInstance();

        BotSocial(BotSocial&&) = delete;
        BotSocial(BotSocial const&) = delete;
        BotSocial& operator=(BotSocial&&) = delete;
        BotSocial& operator=(BotSocial const&) = delete;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Any thread: what the packet for the client of the bot would have told it. These only
        // write into the inbox of the bot.

        /// a player invited the bot into its group (the invitation is stored on the bot)
        void onGroupInvite(BotState& state, uint32_t inviterGuid) const;

        /// a player whispered to the bot
        void onWhisper(Player& bot, Player& sender, std::string const& text);

        void onDuelRequest(BotState& state, uint32_t challengerGuid) const;

        /// a player did an emote with the bot as its target
        void onTextEmote(Player& bot, Player& sender, uint32_t textEmote) const;

        /// a player said something in its group
        void onPartyChat(Player& sender, std::string const& text) const;

        void onTradeRequest(BotState& state, uint32_t traderGuid) const;
        void onGuildInvite(BotState& state, uint32_t inviterGuid) const;

        /// a guild or arena team charter is shown to the bot, `leaderGuid` owns it
        void onCharterOffer(BotState& state, uint32_t leaderGuid) const;

        /// the leader of its group asks who is ready, `tracked`: the group counts the answers
        void onReadyCheck(BotState& state, uint32_t leaderGuid, bool tracked) const;

        /// its group queues for the dungeon finder and the bot has not said its role yet
        void onRoleCheck(BotState& state, Player const& bot, LfgRoleCheck const& roleCheck) const;

        /// somebody summons the bot to a place
        void onSummon(BotState& state, uint32_t summonerGuid, uint32_t mapId, uint32_t instanceId, LocationVector const& position) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Map thread of the bot

        /// answers what is in the inbox and due. Call only when there is something
        /// (SocialState::hasRequests or SocialState::pending).
        void handleRequests(Player& bot, BotState& state);

        /// Once per decision of a bot that is alive. True: the bot is with a player and does
        /// nothing else in this decision.
        bool step(Player& bot, BotState& state, uint32_t thinkTime);

        /// A dead bot in the group of a player: it takes a resurrection that is offered, and
        /// its body waits a while for the player. True: the decision of the bot is made.
        bool handleDeath(Player& bot, BotState const& state) const;

        /// the bot is in the group of a player, its roles come from here
        [[nodiscard]] static bool isWithPlayer(BotState const& state);

        //////////////////////////////////////////////////////////////////////////////////////////

        /// World thread: the bot is with a player, its play session does not end now.
        [[nodiscard]] bool isBusy(uint32_t guidLow) const;

        [[nodiscard]] SocialTotals getTotals() const;

    private:
        void push(BotState& state, SocialRequest&& request, uint32_t delay) const;
        void answer(Player& bot, BotState& state, SocialRequest const& request);

        void answerGroupInvite(Player& bot, BotState& state, SocialRequest const& request);
        void answerCommand(Player& bot, BotState& state, SocialRequest const& request);
        void answerChat(Player& bot, SocialRequest const& request);
        void answerDuel(Player& bot) const;
        void answerGuildInvite(Player& bot, SocialRequest const& request) const;
        void answerCharter(Player& bot, SocialRequest const& request) const;
        void answerReadyCheck(Player& bot, SocialRequest const& request) const;
        void answerRoleCheck(Player& bot, BotState& state, SocialRequest const& request);
        void answerSummon(Player& bot, BotState& state, SocialRequest const& request) const;
        void answerProposal(Player& bot, BotState& state, uint32_t thinkTime) const;

        [[nodiscard]] bool isFree(Player& bot, BotState const& state) const;
        void begin(Player& bot, BotState& state, uint32_t inviterGuid);
        void leave(Player& bot, BotState& state);
        void backToPlan(BotState& state) const;
        void lookAtGroup(Player& bot, BotState& state);
        void applyRoles(Player& bot, BotState& state) const;
        [[nodiscard]] Player* followedPlayer(Player& bot, SocialState const& social, Group const* group) const;
        void followToMap(Player& bot, BotState& state, Player& player, uint32_t thinkTime);
        void pickTarget(Player& bot, BotState& state, Player& player, uint32_t thinkTime) const;
        void pickCorpse(Player& bot, BotState& state) const;
        bool stepLeaving(Player& bot, BotState& state, uint32_t thinkTime);

        /// true: this sender may get a line of small talk now
        bool takeReplySlot(uint32_t senderGuid);

        void touchSeat(uint32_t guidLow);
        void dropSeat(uint32_t guidLow);

        mutable std::mutex m_seatMutex;                     // m_seats. Leaf.
        std::unordered_map<uint32_t, uint32_t> m_seats;     // low guid of a bot with a player, unix time of its last sign of life

        std::mutex m_replyMutex;                            // m_replies. Leaf.
        std::unordered_map<uint32_t, uint32_t> m_replies;   // low guid of a player, unix time of the last small talk it got

        std::atomic<uint64_t> m_invitesAccepted = 0;
        std::atomic<uint64_t> m_invitesDeclined = 0;
        std::atomic<uint64_t> m_commands = 0;
    };
}

#define sBotSocial Bots::BotSocial::getInstance()
