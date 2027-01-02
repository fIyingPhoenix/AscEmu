/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotAuction.hpp"
#include "BotBattle.hpp"
#include "BotDungeonEvent.hpp"
#include "BotCombat.hpp"
#include "BotFood.hpp"
#include "BotMemory.hpp"
#include "BotProfession.hpp"
#include "BotQuest.hpp"
#include "BotDuel.hpp"
#include "BotFishing.hpp"
#include "BotFly.hpp"
#include "BotHuman.hpp"
#include "BotSocial.hpp"
#include "BotSurvival.hpp"
#include "BotSwim.hpp"
#include "BotTravel.hpp"
#include "BotUpkeep.hpp"
#include "BotGoals.hpp"
#include "BotTraining.hpp"
#include "BotWalk.hpp"
#include "Platform/SymbolVisibility.hpp"
#include "Utilities/LocationVector.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

class Player;
class Creature;
class Unit;
class WorldSession;
class SpellInfo;

//////////////////////////////////////////////////////////////////////////////////////////
// Test bots
//
// Characters that play by themselves, to put load on a realm without clients. A bot is a
// normal Player with a normal WorldSession that has no network socket. It has its own
// characters in the database (account ids from BotAccountBase up, no row in the accounts
// table) and takes every code path a player takes.
//
// Realistic mode (Bots.Realistic in bots.conf, the default) spreads the bots over the world the way
// players are spread:
// - most of them hunt alone somewhere on a continent, at the level of that place. They rest,
//   walk or ride to the next place, go to a town to sell and repair, run back to their corpse
//   when they die, talk, and log out and in again
// - some stand and walk around in the cities
// - some hunt in parties
// - some parties go into a dungeon, some raid groups into a raid
// - some stand in a city, queue for a battleground and fight the other faction there
//
// Simple mode leaves every bot in its starting zone at level 1.
//
// A bot that comes to a town uses the auction house and the mailbox, see BotAuction.hpp.
// Bots have professions: they gather herbs and ore, skin and craft, see BotProfession.hpp.
// A share of the bots that hunt alone does quests, see BotQuest.hpp.
//
// This is a load and regression tool. The bots do not trade with each other,
// and there are no arenas (this core cannot start one). In a battleground they fight the
// other side, they do not carry flags or take bases.

namespace Bots
{
    struct DungeonRoute;
    struct DungeonSpot;

    /// why a group gave a dungeon up
    enum class GiveUp : uint8_t
    {
        MaxWipes,       // it wiped too often, at more places than it may leave out
        NothingLeft,    // it has been everywhere and found no boss it could kill
        NoWay,          // it saw creatures and found no way to them
        Incomplete,     // its members did not all come in, or not rested, for too long
        GuideGone,      // the one who goes first never came in or went offline
        Stuck,          // no pull and no step forward for minutes
        Other,          // the last boss was dead before the group killed one
        Count
    };

    /// account ids of the bots, far above anything the logon server hands out
    inline constexpr uint32_t BotAccountBase = 0x70000000u;

    enum class Role : uint8_t
    {
        Simple,     // starting zone, level 1 (the old behaviour)
        Solo,       // hunts alone
        City,       // stands and walks in a city
        Party,      // hunts in a party
        Dungeon,    // party that goes into a dungeon
        Raid,       // raid group of up to ten that goes into a raid
        Pvp         // waits in a city for a battleground and fights in it
    };

    /// what a bot is meant to do, decided once per server run from its number
    struct Plan
    {
        Role role = Role::Simple;
        uint32_t level = 0;
        uint32_t teamBit = 1;
        uint32_t homeMap = 0;
        LocationVector home;                    // for a dungeon party: in front of the door
        uint32_t partyKey = 0;
        uint32_t leaderGuid = 0;                // low guid, the bot itself when it leads
        uint32_t dungeonMap = 0;
        LocationVector dungeonEntrance;
        bool hasDungeonDoor = false;
        LocationVector dungeonDoor;             // outside: the door a player walks into
        std::vector<LocationVector> cityPoints;
    };

    /// what a bot remembers between two updates, owned by its session
    struct BotState
    {
        Plan plan;

        uint32_t thinkTimer = 0;            // ms until the bot decides again
        uint32_t wanderTimer = 0;           // ms until the next walk
        uint32_t moveTimer = 0;             // ms until a new move order may be given
        uint32_t deadTimer = 0;             // ms the bot has been dead
        uint32_t lootTimer = 0;             // ms left to reach the corpse
        uint32_t healTimer = 0;             // ms until the bot may heal itself again
        uint64_t targetGuid = 0;
        uint64_t lootGuid = 0;
        uint32_t lootOpenUntil = 0;         // ms time until which it kneels at the open corpse, 0: not open
        uint32_t spellCursor = 0;
        uint32_t spellLevel = 0;            // level the spell lists were made for

        // where the bot is, for the status of the manager (read by other threads)
        std::atomic<uint32_t> mapId = 0;
        std::atomic<int32_t> instanceId = 0;
        std::atomic<uint32_t> lastUpdate = 0;   // unix time of the last update in world

        bool hasHome = false;
        LocationVector home;                // the bot stays around this place
        std::vector<SpellInfo const*> attackSpells;
        std::vector<SpellInfo const*> healSpells;

        // realistic mode
        bool prepared = false;              // level, spells and equipment are checked
        uint32_t homeTimer = 0;             // ms until the bot may be sent home again
        bool sitting = false;
        bool eating = false;            // sits to eat and drink after a fight
        bool mounted = false;
        bool travelling = false;
        LocationVector travelTarget;
        uint32_t travelTimer = 0;           // ms until the bot moves on to another place
        uint8_t errand = 0;                 // 1: on the way to a town, 2: in the town, 3: on the way back, 4: in the town, at its craft
        uint32_t errandTimer = 0;
        LocationVector huntingGround;       // where the errand started
        uint32_t bagTimer = 0;
        uint32_t gearTimer = 0;             // ms until the bot looks through its backpack for better equipment
        uint32_t talentKey = 0;             // the level and the role its talents were chosen for, 0: not chosen yet
        uint8_t gearKey = 0;                // the role and the kind of play its equipment was chosen for, 0: not chosen yet
        uint32_t chatTimer = 0;
        uint32_t idleTimer = 0;             // city: ms left to stand around
        bool repopAsked = false;
        uint32_t ghostTimer = 0;
        uint32_t ghostStuckTimer = 0;
        LocationVector ghostLastPos;
        uint32_t partyTimer = 0;            // ms until the leader looks for its members again
        bool anchored = false;              // called to a place with .bot here: it does not move on
        uint8_t dungeonStage = 0;           // leader: 0 gathers, 1 on the way in, 2 inside
        uint32_t dungeonTimer = 0;
        uint8_t dungeonTries = 0;
        uint32_t bgTimer = 0;               // ms until the next step for the battleground (queue, enter, leave)
        uint32_t bgQueueTimer = 0;          // ms until it queues again when no battleground came up
        uint32_t bgInside = 0;              // ms in the battleground
        bool bgSpiritAsked = false;         // waits at the spirit guide
        uint32_t enterTimer = 0;            // member: ms until it may follow into the dungeon again
        uint32_t doorTimer = 0;             // ms on the way to the door of the dungeon

        // the way to a far place, see BotTravel.hpp
        TravelState travel;

        // the way on foot, see BotWalk.hpp
        WalkState walk;
        SwimState swim;
        FlyState fly;
        ShortWalk shortWalk;                // ... to what it fights, loots, gathers or follows

        // class play, see BotCombat.hpp
        SpellBook book;                     // the spells of the bot by what they do
        CombatRole combatRole = CombatRole::Damage;
        std::vector<uint64_t> partyGuids;   // the other members of its party that are logged in
        uint64_t tankGuid = 0;              // the tank of the party, 0: none or the bot itself
        uint32_t roleTimer = 0;             // ms until the roles of the party are looked at again
        uint32_t upkeepTimer = 0;           // ms until the next look at buffs, pet and heals outside of a fight
        bool clockSet = false;              // the two times below are set
        uint32_t buffCheckAt = 0;           // ms time of the next look at stance and buffs in a fight
        uint32_t enemyScanAt = 0;           // ms time of the next count of the enemies around the victim
        uint32_t enemyCount = 0;            // creatures that fight the party next to the victim
        uint64_t looseGuid = 0;             // a creature that is on a member of the party and not on the bot
        bool looseOnHealer = false;         // ... and that member is a healer
        uint64_t holdGuid = 0;              // the victim the bot leaves to the tank first
        uint32_t holdUntil = 0;             // ms time until which it does so
        std::vector<uint64_t> healerGuids;  // the other healers of its party
        uint64_t escortGuid = 0;            // a player who is the tank or the leader of the group: the bots follow, they never pull
        bool countsForGroup = false;        // the bot with the lowest guid of its group: it counts what the group does
        uint32_t fightStartedAt = 0;        // ms time at which the fight the bot is in began
        uint32_t lastFightAt = 0;           // ms time of its last decision in a fight
        uint64_t backOffGuid = 0;           // a creature that turned to the bot and that it leaves to the tank
        uint32_t backOffAt = 0;             // ms time at which it let go of it
        uint32_t sightCheckedAt = 0;        // healer: ms time of the last look whether it sees its tank

        // a group in a dungeon, see BotMgr::playDungeon()
        uint32_t groupTimer = 0;            // ms until the one who goes first looks at its group and at what is ahead
        uint32_t groupWait = 0;             // ms the group has not been ready for the next pull
        uint32_t clearTimer = 0;            // ms with nothing left to pull
        uint32_t stuckTimer = 0;            // ms without a pull while something is left
        uint64_t walkGuid = 0;              // the creature the group walks to or pulls
        uint32_t walkTimer = 0;             // ms on the way to it
        std::array<uint64_t, 4> skipGuids = {};     // creatures the group found no way to
        uint8_t skipNext = 0;
        uint32_t groundTimer = 0;           // ms until the next look at the ground under its feet
        bool isCatchingUp = false;          // goes after the one it follows from far away
        bool isLeftBehind = false;          // ... and has found no way to it
        uint32_t catchUpMap = 0;
        LocationVector catchUpGoal;         // ... its aim: where that one was
        bool guideSeen = false;             // the one it follows was in the dungeon with it
        uint32_t guideAway = 0;             // ... ms since it is not
        uint32_t wipeSeen = 0;              // dead: ms in which nobody of the group was alive next to it
        uint32_t deadCalm = 0;              // dead: ms in which the group next to it did not fight
        uint8_t wipes = 0;                  // wipes in a row at the same place
        bool hasWipeSpot = false;
        LocationVector wipeSpot;            // where it fell in the last wipe
        uint8_t bossKills = 0;              // the one who goes first: bosses the group killed in this visit
        std::array<uint64_t, 6> bossGuids{}; // ... and which
        std::array<uint64_t, 4> routeKilled{}; // the places of the instance whose boss the group killed, one bit each
        uint32_t bossWait = 0;              // ms it has waited for the group to be rested before a boss
        std::array<uint64_t, 6> bossPulled{}; // the bosses it has counted as pulled
        uint8_t bossPulledNext = 0;
        uint32_t pullAt = 0;                // ms time of the last pull the group chose, 0: none
        bool pullBoss = false;              // ... and it was a boss
        uint32_t progressTimer = 0;         // ms without a pull and without a step forward on its way
        bool patrolNear = false;            // a creature that walks is near and cannot be pulled yet
        uint32_t patrolWait = 0;            // ms it has waited for that one
        uint8_t staleEntries = 0;           // leader: times in a row the party came into a dungeon that was done already
        bool dungeonClosed = false;         // leader: the dungeon cannot be made new, the party stays outside
        std::array<uint64_t, 4> routeSeen{}; // the places of a boss it has been to and found no boss to fight
        std::array<uint64_t, 4> routeMissing{}; // ... twice: this boss is not there for the group
        bool hasPulled = false;             // it pulled something in this visit
        bool pullCounted = false;           // the fight it is in is counted as a pull
        std::array<uint64_t, 4> routeDone{}; // the places of the instance it has been to, one bit each
        uint16_t routeTarget = 0xFFFF;      // the place it walks to, 0xFFFF: none
        uint32_t routeTimer = 0;            // ms it has not come nearer to that place
        float routeBest = 0.0f;             // how near it has come
        uint32_t behindAt = 0;              // ms time it last went behind its victim
        std::array<LocationVector, 3> avoidSpots{}; // where the group wiped too often: left out from now on
        uint8_t avoidCount = 0;
        bool dungeonQuit = false;           // the dungeon is finished or given up: on the way out
        uint32_t dungeonPause = 0;          // leader: ms outside before the party goes in again
        bool dungeonReset = false;          // leader: the dungeon is reset before the party goes in again
        bool leadWalking = false;           // the one who goes first walked on at its last look
        bool addsCounted = false;           // ... more came into the fight of its pull than it had counted: told once
        std::array<LocationVector, 4> crumbs{}; // where it has walked in the dungeon: the way back to a place to rest
        uint8_t crumbNext = 0;
        uint8_t crumbCount = 0;
        uint32_t retreatTimer = 0;          // ms it has walked back before a rest
        uint32_t fleeLookAt = 0;            // ms time of its last look for a creature that runs away
        uint32_t summonAt = 0;              // leader: ms time it last called its members to the door, 0: never
        LocationVector pullFrom;            // the tank: where it stood when it chose its pull, the pack is brought there
        bool pullBackArmed = false;         // ... and it goes back there when the pack has seen it
        uint32_t pullBackUntil = 0;         // ... ms time until which it does so, 0: not on its way back
        uint8_t skippedWipes = 0;           // wipes of this visit next to a place the group has left out
        bool lastBossKilled = false;        // the group killed the boss its dungeon ends with
        bool leadsNow = false;              // it goes first in its dungeon
        uint8_t timeKind = 0;               // ... and what its group did at its last look, for the statistics
        bool diedFirstAtBoss = false;       // it lies dead, and was the first of its group to die in a fight with a boss

        // what the memory of the bots is told and asked, see BotMemory.hpp
        uint32_t visitStartedAt = 0;        // the one who goes first: ms time of its first look in this visit, 0: none yet
        uint8_t visitWipes = 0;             // ... wipes of the group in this visit
        bool visitNoted = false;            // ... how the visit ended is told
        bool visitExplores = false;         // ... this visit is played without the memory
        bool hasPullPlace = false;          // ... the place of the pack it pulled last is set
        bool pullFought = false;            // ... and the group has fought there
        uint32_t pullPlace = 0;             // ... that place
        uint8_t pullSize = 0;               // ... creatures in the pack that findPull() returned last
        uint64_t memoryFightGuid = 0;       // the creature it fights
        uint32_t memoryFightAt = 0;         // ... ms time since when
        uint32_t groundSince = 0;           // alone: ms time up to which its minutes at the hunting ground are told, 0: none yet
        bool hasGroundSpot = false;         // alone: the hunting ground it chose last is set
        LocationVector groundSpot;          // ... that one

        // the dungeon finder, see BotDungeonFinder.hpp
        uint8_t finderStage = 0;            // Bots::FinderStage, 0: the bot does not use the finder
        uint32_t finderTimer = 0;           // ms until the next look at the finder
        uint32_t finderTime = 0;            // ms in the queue, then ms in the dungeon
        uint32_t finderIdle = 0;            // ms of waiting: for the group, for the way in, without a fight
        uint32_t finderAcceptIn = 0;        // ms until the offered group is answered
        uint32_t finderAnswered = 0;        // the offer that was answered last
        uint32_t finderDungeon = 0;         // the random dungeon the bot queued for
        uint32_t finderMap = 0;             // map of the dungeon the finder picked
        uint32_t finderGroup = 0;           // id of the group the finder made
        uint8_t finderRoles = 0;            // the role the bot queued with
        bool finderFinished = false;        // the last boss of the dungeon is dead
        bool finderLeaving = false;         // out of the group, on the way out of the dungeon
        Plan finderPlan;                    // what the bot did before, it goes back to it
        std::atomic<uint32_t> finderProposal = 0;       // a group is offered (set by the thread that offers it)
        std::atomic<bool> finderWithPlayers = false;    // ... and players are in it

        // the auction house and the mailbox, see BotAuction.hpp
        AuctionVisit auction;

        // gathering and crafting, see BotProfession.hpp
        ProfessionState profession;

        // what it eats and drinks, see BotFood.hpp
        FoodState food;

        // potions, trinkets, racial abilities and running away, see BotSurvival.hpp
        SurvivalState survival;

        // pauses, breaks and what it says, see BotHuman.hpp
        HumanState human;

        // its duels, see BotDuel.hpp
        DuelState duel;

        // its fishing, see BotFishing.hpp
        FishingState fishing;

        // what it uses when a dungeon does not go on, see BotDungeonEvent.hpp
        DungeonEventState dungeonEvent;

        // what it does in a battleground, see BotBattle.hpp
        BattleState battle;

        // its mount, see BotUpkeep.hpp
        UpkeepState upkeep;

        // what it does next, and what it learns, see BotGoals.hpp and BotTraining.hpp
        GoalState goals;
        TrainingState training;

        bool routeAims = false;             // the one who goes first: it is on its way to a boss, and fights only what stands in that way
        uint16_t visitPulls = 0;            // ... packs it pulled in this visit
        uint16_t aimBlocked = 0xFFFF;       // ... the place of a boss it finds no way to from where it is, 0xFFFF: none
        uint32_t healWait = 0;              // ms it has waited for the healer of its group instead of eating
        uint32_t absentTimer = 0;           // ... ms a member has not been in the dungeon
        std::array<uint32_t, 4> liveVisit{};    // what of its visit is in the sums of the visits that run: 1, minutes, pulls, bosses
        uint16_t routeAim = 0xFFFF;         // the one who goes first: the place of the boss it goes to, kept until that one is dead or has no way. 0xFFFF: none
        uint16_t aimArrived = 0xFFFF;       // ... the place of a boss it came to and has not fought at yet
        bool aimFar = false;                // ... the place it goes to is near in a straight line and far on the ground
        uint32_t aimFarAskedAt = 0;         // ... ms time at which that was asked. 0: not asked
        uint16_t aimLastFor = 0xFFFF;       // ... the place aimLast is for
        uint32_t aimWalked = 0;             // ... ms it has walked toward it
        uint32_t aimAskedAt = 0;            // ... ms time at which it last asked for the ways to the bosses. 0: asks at its next look
        float aimWay = 0.0f;                // ... yards of way to it, as asked last
        float aimWayBest = 0.0f;            // ... the least of them. 0: not asked
        float aimLast = 0.0f;               // ... how far it was in a straight line at the last look
        uint64_t pullGuid = 0;              // the one who goes first: the creature of its last pull
        bool pullUnfought = false;          // ... that pull ended without a fight
        uint8_t pullRepeats = 0;            // ... and was begun again this often
        LocationVector lookPos;             // ... where it stood at its last look, and when (ms time)
        uint32_t lookMs = 0;
        bool restedPull = false;            // the one who goes first: it waits for the group to be rested before a boss or a big pack
        bool wipeNoted = false;             // dead: the wipe it lies in is counted
        uint32_t selfRiseAt = 0;            // ms time at which it last came back to life by itself, or looked whether it can. 0: never
        bool restedNext = false;            // its group has wiped: the next fight is begun rested, the ones after it as always
        uint8_t gatePhase = 0;              // leader in front of its dungeon: 0 the group forms, 1 it gathers at the door, 2 it hunts outside
        uint8_t gateMissing = 0;            // ... members it waits for at the door
        uint8_t censusMissing = 0;          // what of gateMissing is in the count of all bots
        uint16_t censusMask = 0;            // what this bot is counted as in the counts of all bots, see updateCensus()
        uint32_t censusAt = 0;              // ms time it was counted last, 0: never
        bool absentWaited = false;          // the one who goes first: it has waited for who is not in the dungeon, not again before every pack

        // its quests, see BotQuest.hpp
        QuestState quest;

        // the players it plays with and what they ask of it, see BotSocial.hpp
        SocialState social;
    };

    struct Totals
    {
        uint32_t bots = 0;
        uint32_t inWorld = 0;
        uint32_t onBreak = 0;               // between two play sessions
        uint32_t notUpdated = 0;            // have a session and were not updated lately: logging in, between two maps, or on a map that is behind
        uint32_t solo = 0;
        uint32_t city = 0;
        uint32_t party = 0;
        uint32_t dungeon = 0;
        uint32_t raid = 0;
        uint32_t pvp = 0;
        uint64_t kills = 0;
        uint64_t casts = 0;
        uint64_t lootedItems = 0;
        uint64_t lootedCopper = 0;
        uint64_t deaths = 0;
        uint64_t walks = 0;
        uint64_t journeys = 0;
        uint64_t corpseRuns = 0;
        uint64_t townVisits = 0;
        uint64_t chats = 0;
        uint64_t logins = 0;
        uint64_t logouts = 0;
        uint64_t partiesFormed = 0;
        uint64_t dungeonEntries = 0;
        uint64_t bgQueues = 0;
        uint64_t bgEntries = 0;
        uint64_t pvpKills = 0;
        uint64_t flights = 0;               // flights with a flight master
        uint64_t learnedFlights = 0;        // flight masters they came to for the first time
        uint64_t transportRides = 0;        // boats and zeppelins boarded
        uint64_t portals = 0;               // walks through a portal between two continents
        SwimTotals swim;
        FlyTotals fly;
        uint64_t catchUps = 0;              // times a bot went after its group from far behind
        uint64_t teleportFallbacks = 0;     // journeys that ended with a teleport
        uint64_t finderJoins = 0;           // times a bot joined the queue of the dungeon finder
        uint64_t finderGroups = 0;          // groups with bots that the dungeon finder made
        uint64_t finderDungeons = 0;        // dungeons that such a group finished
        uint64_t finderCleared = 0;         // dungeons such a group went through without the reward of the finder
        uint64_t placesSkipped = 0;         // places in a dungeon a group left out after it had wiped there too often
        uint64_t pulls = 0;                 // packs a group in a dungeon pulled
        uint64_t unplannedFights = 0;       // fights in a dungeon that began without a pull
        uint64_t unplannedResting = 0;      // ... while the group stood
        uint64_t unplannedWalking = 0;      // ... while it walked
        uint64_t unplannedAdds = 0;         // pulls into which more creatures came than the pack had
        uint64_t firstTank = 0;             // fights without a pull: who was attacked, the tank
        uint64_t firstHealer = 0;
        uint64_t firstDamage = 0;
        uint64_t firstPet = 0;
        uint64_t attackerPatrol = 0;        // ... and by a creature that walks around
        uint64_t attackerStanding = 0;      // ... or by one that stands at its place
        std::array<uint64_t, 5> aimStats{}; // ways of groups to a boss: taken, no path, not nearer standing, not nearer walking, given up
        std::array<uint64_t, 3> pullStats{};    // pulls: on the way to a boss, while everything is cleared, that became a fight
        std::array<uint64_t, 2> selfRises{};    // wipes after which a member came back by itself where it lay, and those where enemies stood too near for that
        std::array<uint64_t, 8> pullEnds{};     // pulls without a fight: not reached, creature gone, dead, not attackable, too far, other | begun again, given up after that
        std::array<uint64_t, 5> walkMeasure{};  // the one who goes first walks: tenths of yards toward a boss, otherwise | ms of those | ms in which it did not move
        std::array<uint64_t, 7> aimEnds{};      // aims of groups ended: boss killed, at its place without a fight, not nearer, walked too long, (free) | taken with a whole way, with a cut way
        int64_t aimGain = 0;                    // tenths of yards the ones who go first came nearer to their aim, in a straight line
        std::array<uint64_t, 2> turnBacks{};    // seconds the ones who go first walked back: to rest, for a member behind
        std::array<uint64_t, 4> eatWaits{};     // seconds a group waited for a member that rests: sits with a meal, sits with nothing, stands with low health, with low mana
        std::array<uint64_t, 4> restedWaits{};  // seconds a group was waited for to be rested: before a boss, a big pack, where it wiped, where groups before wiped
        uint64_t walkSkips = 0;             // ways of a group to a pack that it gave up as no way
        uint64_t membersSummoned = 0;       // members a party called to the door of its dungeon
        uint64_t wipes = 0;                 // times a whole group died in a dungeon
        uint64_t bossKills = 0;             // bosses that groups killed
        uint64_t bossPulls = 0;             // bosses that groups pulled
        uint64_t bossesNotAvailable = 0;    // bosses a group came to twice and could not fight
        std::array<uint64_t, static_cast<size_t>(Bots::GiveUp::Count)> giveUps{}; // dungeons given up, by cause
        uint64_t wipesAtBoss = 0;           // wipes in a fight with a boss
        uint64_t wipesAtTrash = 0;          // ... in a fight the group began with other creatures
        uint64_t wipesWalking = 0;          // ... in a fight the group did not begin
        uint64_t dungeonsBossesLeft = 0;    // dungeons a party left with a boss dead and others alive
        uint64_t leftNearSkipped = 0;       // ... after wipes next to a place it had left out
        uint64_t leftWipeLimit = 0;         // ... with every other place done and one left out after its wipes
        uint64_t leftNoPlace = 0;           // ... with every place done and none left out
        uint64_t finishedBossKills = 0;     // bosses killed in the visits that were finished
        uint64_t finishedBossKnown = 0;     // ... of this many that stood on their way
        uint64_t leftBossKills = 0;         // the same for the visits that ended with bosses alive
        uint64_t leftBossKnown = 0;
        std::array<uint64_t, 15> groupTime{}; // ms of the groups in dungeons, by what they did: see TimeKind in BotMgr.cpp
        std::array<int64_t, 16> census{};   // bots by what they are now, see updateCensus()
        std::array<int64_t, 4> liveVisit{};     // the visits that run now: how many, the sum of their minutes, pulls, bosses killed
        std::array<uint64_t, 5> endedVisits{};  // the visits that ended: how many, ms, pulls, bosses killed, bosses that stood there
        std::array<int64_t, 2> gateMissing{};   // members the leaders wait for at the door: dungeons, raids
        std::array<uint64_t, 3> bossFirstDeaths{}; // wipes at a boss by who died first: tank, healer, damage
        uint32_t finderQueued = 0;          // bots that wait in the queue of the dungeon finder right now
        uint64_t dungeonsFinished = 0;      // dungeons that a party of the bots finished
        uint64_t dungeonsGivenUp = 0;       // dungeons that a party of the bots gave up
        uint64_t auctionsPosted = 0;        // auctions the bots created
        uint64_t auctionsBought = 0;        // auctions the bots bought out
        uint64_t mailsTaken = 0;            // mails of the auction house the bots emptied
        uint64_t nodesGathered = 0;         // herbs and ore veins the bots gathered
        uint64_t corpsesSkinned = 0;        // corpses the bots skinned
        uint64_t itemsCrafted = 0;          // casts of a recipe that made an item
        Bots::FoodTotals food;              // what the bots ate, drank, bought and conjured
        Bots::SurvivalTotals survival;      // what they used to stay alive
        Bots::HumanTotals human;            // breaks, answered emotes, lines in a group
        Bots::DuelTotals duels;
        Bots::BattleTotals battle;          // banners, flags
        Bots::UpkeepTotals upkeep;          // mounts, bags, repairs, hearthstones
        Bots::TrainingTotals training;      // lessons, mounts bought
        uint64_t goalsFailed = 0;           // errands that did not work
        uint64_t idleActivities = 0;        // times a bot got nothing done for a long time
        uint64_t fishCaught = 0;            // times a bot took something off the hook
        Bots::WalkTotals walk;              // long ways on foot
        uint64_t questsAccepted = 0;        // quests the bots took from a giver
        uint64_t questsCompleted = 0;       // quests the bots handed in
        uint64_t questObjects = 0;          // crates and plants the bots emptied for a quest
        DungeonEventTotals dungeonEvents;
        uint64_t questsAbandoned = 0;       // quests the bots gave up
        uint64_t invitesAccepted = 0;       // group invitations of players the bots accepted
        uint64_t invitesDeclined = 0;       // ... and declined
        uint64_t whisperCommands = 0;       // whispered orders of players the bots followed
        uint64_t packets = 0;               // what the server would have sent to the clients of the bots
        uint64_t packetBytes = 0;
    };
}

class SERVER_DECL BotMgr
{
    // a bot in the group of a player hunts, loots and moves with the code of the manager
    friend class Bots::BotSocial;
    friend class Bots::BotHuman;
    friend class Bots::BotDuel;
    friend class Bots::BotFishing;
    friend class Bots::BotUpkeep;
    friend class Bots::BotSwim;
    friend class Bots::BotFly;
    friend class Bots::BotBattle;
    friend class Bots::BotQuest;

private:
    BotMgr() = default;
    ~BotMgr() = default;

public:
    static BotMgr& getInstance();

    BotMgr(BotMgr&&) = delete;
    BotMgr(BotMgr const&) = delete;
    BotMgr& operator=(BotMgr&&) = delete;
    BotMgr& operator=(BotMgr const&) = delete;

    /// reads the bot characters that exist, call once after the databases are up
    void initialize(uint32_t autoSpawn);

    /// asks for `count` more bots, the world thread starts them at its next update
    /// (and creates their characters when there are not enough)
    void requestBots(uint32_t count);

    /// logs out `count` bots (0 = all), returns how many
    uint32_t removeBots(uint32_t count);

    /// brings up to `count` bots that hunt alone to the caller, with its level, and keeps
    /// them there (map thread of the caller). Returns how many were called.
    uint32_t callBots(Player& caller, uint32_t count);

    // The commands for a look at single bots, see BotReport.cpp. The map of the bot does the work
    // and sends the lines to the caller. False or 0: no such bot in the world.

    /// one line for each of the nearest bots on the map of the caller
    uint32_t listBots(Player const& caller, uint32_t count);

    /// what a bot does, has and is after
    bool reportBot(Player const& caller, uint32_t botGuidLow);

    /// the durability of everything it wears is set to that
    bool wearBot(Player const& caller, uint32_t botGuidLow, uint32_t percent);

    /// it goes to sell and repair now, when it is free
    bool sendBotToTown(Player const& caller, uint32_t botGuidLow);

    /// world thread: logins, map changes, sessions that end and start, the log line
    void update(uint32_t diff);

    /// map thread, from Player::Update
    void updateBot(Player& bot, Bots::BotState& state, uint32_t diff);

    /// a packet for the client of a bot: there is none, it is counted (any thread)
    void countPacket(size_t bytes) { m_packets.fetch_add(1, std::memory_order_relaxed); m_packetBytes.fetch_add(bytes, std::memory_order_relaxed); }

    /// a session with a bot state is being deleted
    void onSessionDestroyed(WorldSession const* session);

    /// closes the loot window of a bot the way its client does (map thread)
    void releaseLoot(Player& bot, uint64_t lootGuid) const;
    void closeLoot(Player& bot, Bots::BotState& state) const;

    /// ms a bot stays at what it has opened, before it has taken everything
    static uint32_t getLootTime();

    /// no bot is touched after this (server shutdown)
    void shutdown();

    /// Class play: the bots fight with the spells of their class in a role (tank, healer,
    /// damage). Off: every damaging spell in turn, as before.
    void setClassPlay(bool enabled) { m_classPlay.store(enabled, std::memory_order_relaxed); }
    [[nodiscard]] bool isClassPlay() const { return m_classPlay.load(std::memory_order_relaxed); }

    /// forgets what a bot remembers of its visit to a dungeon (map thread of the bot)
    static void clearDungeonVisit(Bots::BotState& state);

    /// How the visit of its group to a dungeon ended, for the memory of the bots: told once
    /// per visit, by the one who goes first. (map thread of the bot)
    void noteDungeonOutcome(Player& bot, Bots::BotState& state, Bots::DungeonOutcome outcome);

    /// a dungeon the parties of the bots go to: one a group of bots can fight in (any thread)
    [[nodiscard]] static bool isDungeonForBots(uint32_t mapId);

    [[nodiscard]] Bots::Totals getTotals() const;
    /// "map 0 instance 0: 12 bots" lines for .bot status
    [[nodiscard]] std::vector<std::string> describeDistribution() const;

private:
    struct Record
    {
        uint32_t accountId = 0;
        uint32_t guidLow = 0;
        WorldSession* session = nullptr;    // nullptr: not started. Guarded by m_sessionMutex.
        bool wanted = false;                // asked for and not removed (it may be logged out for a while)
        uint32_t loginDelay = 0;            // ms until the login may be asked for
        uint32_t loginWait = 0;             // ms since the login was asked for
        bool loginRequested = false;
        bool countedLogin = false;

        bool created = false;               // the character was made in this run: it is put at its place
        bool planned = false;
        bool placed = false;                // the character stands where its plan wants it
        Bots::Plan plan;
        uint32_t sessionLeft = 0;           // ms until the bot logs out for a while (0: stays)
        uint32_t restartIn = 0;             // ms until a logged out bot comes back

        // where the character was saved, read at the start
        bool savedKnown = false;
        uint32_t savedMap = 0;
        float savedX = 0.0f;
        float savedY = 0.0f;
        uint32_t savedLevel = 0;
    };

    struct Party
    {
        uint32_t leaderGuid = 0;
        std::vector<uint32_t> members;      // low guids, the leader first
        Bots::DungeonSpot const* dungeon = nullptr; // a dungeon party or raid group put together by role: where it goes
        bool raid = false;                  // ... it is a raid group
        uint32_t teamBit = 0;               // ... its side
        std::vector<uint8_t> classes;       // ... and the classes of its members
    };

    uint32_t addBots(uint32_t count);
    bool createCharacter(Record& record, uint32_t index, WorldSession* session);
    void startSession(Record& record);
    void makePlan(Record& record, uint32_t index);
    bool joinRoleParty(Record& record, Bots::DungeonSpot const& spot, bool raid, uint8_t playerClass);
    void placeCharacter(Record& record);
    [[nodiscard]] uint32_t sessionLength(Record const& record) const;

    // map thread
    void updateSimple(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    void updateRealistic(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    bool handleDeath(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    bool updatePvp(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    [[nodiscard]] Player* findEnemyPlayer(Player& bot, float range) const;
    bool grindStep(Player& bot, Bots::BotState& state, bool searchNew, bool elitesToo);
    void updateSolo(Player& bot, Bots::BotState& state, uint32_t thinkTime, bool errands);
    void updateCity(Player& bot, Bots::BotState& state);
    void updateMember(Player& bot, Bots::BotState& state, Player& leader);
    void updateDungeonLeader(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    void updateDungeonMember(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    void formParty(Player& leader, Bots::BotState& state);

    // a group in a dungeon
    enum class GroupNeed : uint8_t
    {
        Ready,      // together, alive, rested
        Rest,       // somebody is low on health, a healer low on mana
        Apart,      // somebody is not here yet
        Dead,       // somebody is dead
        Fight       // somebody fights
    };

    [[nodiscard]] bool isInDungeonGroup(Player& bot, Bots::BotState const& state) const;
    [[nodiscard]] Player* dungeonGuide(Player& bot, Bots::BotState const& state, bool& leads) const;
    void playDungeon(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    void leadDungeon(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    bool walkRoute(Player& bot, Bots::BotState& state, Bots::DungeonRoute const& route);
    bool chooseAim(Player& bot, Bots::BotState& state, Bots::DungeonRoute const& route, bool& isBossLeft);
    void noteWalkSample(Player& bot, Bots::BotState const& state, uint8_t doing);
    void followInDungeon(Player& bot, Bots::BotState& state, Player& guide, uint32_t thinkTime);
    void quitDungeon(Player& bot, Bots::BotState& state);
    /// what the one who goes first waits for, for the statistics and for how long it waits
    struct GroupWaitInfo
    {
        uint8_t kind = 0;           // what the wait is counted as, see TimeKind in BotMgr.cpp
        bool isAbsent = false;      // a member is not on the map of the group
        uint8_t eatCause = 0;       // a member rests: it sits with a meal 0, sits with nothing 1, stands with low health 2, with low mana 3
    };

    [[nodiscard]] GroupNeed checkGroup(Player& bot, Bots::BotState const& state, bool rested, GroupWaitInfo* info = nullptr) const;
    [[nodiscard]] Creature* findPull(Player& bot, Bots::BotState& state, Creature*& walkTo);
    void noteBossKill(Player& bot, Bots::BotState& state, Creature& boss);
    void noteBossPull(Bots::BotState& state, uint64_t bossGuid);
    void countGiveUp(Bots::GiveUp cause);
    void noteSoloKill(Player& bot, Bots::BotState& state, Creature& victim) const;
    void noteSoloDeath(Player& bot, Bots::BotState& state) const;
    bool openWay(Player& bot);
    [[nodiscard]] Unit* findGroupTarget(Player& bot, Bots::BotState const& state) const;
    [[nodiscard]] bool isLastBossDead(Player& bot) const;
    bool handleDungeonDeath(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    bool leaveGround(Player& bot, Bots::BotState& state);
    bool travelStep(Player& bot, Bots::BotState& state, LocationVector const& target);
    void goHome(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    bool walkToDoor(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    void setMounted(Player& bot, Bots::BotState& state, bool mounted);
    [[nodiscard]] Bots::TravelClock getClock(Player& bot, Bots::BotState const& state) const;
    void rideTo(Player& bot, Bots::BotState& state, LocationVector const& target);
    void bringPet(Player& bot, const LocationVector& to) const;
    void catchUp(Player& bot, Bots::BotState& state, Player& leader);
    void updatePet(Player& bot, Bots::BotState const& state, Unit* victim) const;
    void noteUnplannedFight(Player& bot, Bots::BotState const& state);
    [[nodiscard]] uint32_t countGroupFight(Player& bot, Bots::BotState const& state) const;
    void noteCrumb(Player& bot, Bots::BotState& state) const;
    bool retreatToRest(Player& bot, Bots::BotState& state, uint32_t thinkTime);
    void summonMembers(Player& bot, Bots::BotState& state);
    bool foodTrip(Player& bot, Bots::BotState& state);
    bool startFoodErrand(Player& bot, Bots::BotState& state);
    bool startTownErrand(Player& bot, Bots::BotState& state);
    bool errandStep(Player& bot, Bots::BotState& state);
    bool startErrand(Player& bot, Bots::BotState& state);
    void noteSoloTime(Player& bot, Bots::BotState const& state, uint32_t thinkTime);
    void endGoal(Player& bot, Bots::BotState& state, bool hasWorked);
    void watchActivity(Player& bot, Bots::BotState& state, uint32_t thinkTime);

    // BotReport.cpp
    bool queueForBot(Player const& caller, uint32_t botGuidLow, std::function<std::vector<std::string>(Player&, Bots::BotState&)> work);
    static std::string describeBot(Player& bot, Bots::BotState const& state);
    static std::vector<std::string> describeBotFully(Player& bot, Bots::BotState const& state);
    void updateCensus(Player& bot, Bots::BotState& state);
    void applyCensus(Bots::BotState& state, uint16_t mask, uint8_t missing);
    void applyLiveVisit(Bots::BotState& state, bool runs, uint32_t minutes, uint32_t pulls, uint32_t bosses);
    void summonInside(Player& bot, Bots::BotState& state);
    void setSitting(Player& bot, Bots::BotState& state, bool sitting);
    void chatter(Player& bot, Bots::BotState& state);
    uint32_t usedBackpackSlots(Player& bot) const;
    void sellAndRepair(Player& bot);
    void queueTeleport(Player& bot, uint32_t mapId, uint32_t instanceId, LocationVector const& position, bool intoInstance);
    [[nodiscard]] Player* playerOnSameMap(Player& bot, uint32_t guidLow) const;
    [[nodiscard]] Party partyOf(uint32_t partyKey) const;

    void rebuildSpells(Player& bot, Bots::BotState& state) const;
    Unit* findTarget(Player& bot, bool onlyAttackers, bool elitesToo) const;
    bool tryLoot(Player& bot, Bots::BotState& state);
    void fight(Player& bot, Bots::BotState& state, Unit& victim);
    void fightClassPlay(Player& bot, Bots::BotState& state, Unit& victim);
    void updateCombatRole(Player& bot, Bots::BotState& state);
    void wander(Player& bot, Bots::BotState& state);
    bool moveNear(Player& bot, Bots::BotState& state, Unit const& target, float distance);

    mutable std::recursive_mutex m_mutex;       // the records. World thread and GM commands.
    mutable std::mutex m_sessionMutex;          // Record::session. Nothing else is locked while it is held.
    mutable std::mutex m_partyMutex;            // m_parties. Leaf.
    std::vector<Record> m_records;              // every bot character, by index
    std::map<uint32_t, Party> m_parties;
    uint32_t m_dungeonParties = 0;
    uint32_t m_nextDungeonParty = 0;            // (m_partyMutex)
    uint32_t m_nextRaidParty = 0;               // (m_partyMutex)
    uint32_t m_raidParties = 0;
    uint64_t m_lastPackets = 0;
    uint64_t m_lastPacketBytes = 0;
    bool m_initialized = false;
    bool m_stopped = false;
    bool m_realistic = true;
    uint32_t m_sessionMinutes = 20;
    uint32_t m_levelCap = 80;
    uint32_t m_logTimer = 0;
    bool m_logging = false;
    std::atomic<uint32_t> m_requested = 0;
    std::atomic<bool> m_classPlay = true;       // set by the world thread, read by the map threads

    std::atomic<uint64_t> m_kills = 0;
    std::atomic<uint64_t> m_casts = 0;
    std::atomic<uint64_t> m_lootedItems = 0;
    std::atomic<uint64_t> m_lootedCopper = 0;
    std::atomic<uint64_t> m_deaths = 0;
    std::atomic<uint64_t> m_deathsByRole[7] = {};   // index: Role
    std::atomic<uint64_t> m_deathsOnTheWay = 0;     // died before it reached its place
    std::atomic<uint64_t> m_walks = 0;
    std::atomic<uint64_t> m_journeys = 0;
    std::atomic<uint64_t> m_corpseRuns = 0;
    std::atomic<uint64_t> m_catchUps = 0;       // went after its group from far behind
    std::atomic<uint64_t> m_rescues = 0;        // put at a place it found no way to (TeleportFallback)
    std::atomic<uint64_t> m_townVisits = 0;
    std::atomic<uint64_t> m_chats = 0;
    std::atomic<uint64_t> m_logins = 0;
    std::atomic<uint64_t> m_logouts = 0;
    std::atomic<uint64_t> m_partiesFormed = 0;
    std::atomic<uint64_t> m_dungeonEntries = 0;
    std::atomic<uint64_t> m_pulls = 0;
    std::atomic<uint64_t> m_unplannedFights = 0;
    std::atomic<uint64_t> m_unplannedResting = 0;
    std::atomic<uint64_t> m_unplannedWalking = 0;
    std::atomic<uint64_t> m_unplannedAdds = 0;
    std::atomic<uint64_t> m_firstTank = 0;
    std::atomic<uint64_t> m_firstHealer = 0;
    std::atomic<uint64_t> m_firstDamage = 0;
    std::atomic<uint64_t> m_firstPet = 0;
    std::atomic<uint64_t> m_attackerPatrol = 0;
    std::atomic<uint64_t> m_attackerStanding = 0;
    std::atomic<uint64_t> m_membersSummoned = 0;
    std::atomic<uint64_t> m_walkSkips = 0;
    std::array<std::atomic<uint64_t>, 4> m_eatWaits{};          // see Totals::eatWaits
    std::array<std::atomic<uint64_t>, 4> m_restedWaits{};       // see Totals::restedWaits
    std::array<std::atomic<uint64_t>, 7> m_aimEnds{};           // see Totals::aimEnds
    std::atomic<int64_t> m_aimGain = 0;
    std::array<std::atomic<uint64_t>, 2> m_turnBacks{};

    // One group that is watched, for the log: where its first one is and where it goes.
    struct WalkSample
    {
        uint32_t guid = 0;
        uint32_t mapId = 0;
        uint32_t entry = 0;
        int32_t aim = -1;
        float way = 0.0f;
        float straight = 0.0f;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        uint32_t visitMs = 0;
        uint32_t pulls = 0;
        uint32_t kills = 0;
        uint32_t at = 0;            // ms time of the look
        uint32_t waited = 0;        // ms it waits for its group
        uint8_t doing = 0;          // what it did since the look before, see TimeKind in BotMgr.cpp
        uint8_t eatCause = 0;
        bool isInCombat = false;
    };
    mutable std::mutex m_sampleMutex;           // m_sample. Leaf.
    WalkSample m_sample;
    std::atomic<uint32_t> m_sampleGuid = 0;     // who is watched, 0: nobody
    std::atomic<uint32_t> m_sampleSeen = 0;     // ms time of its last look
    std::array<std::atomic<uint64_t>, 8> m_pullEnds{};          // see Totals::pullEnds
    std::array<std::atomic<uint64_t>, 5> m_walkMeasure{};       // see Totals::walkMeasure
    std::array<std::atomic<uint64_t>, 2> m_selfRises{};         // see Totals::selfRises
    std::array<std::atomic<uint64_t>, 5> m_aimStats{};          // see Totals::aimStats
    std::array<std::atomic<uint64_t>, 3> m_pullStats{};         // see Totals::pullStats
    std::atomic<uint64_t> m_wipes = 0;
    std::atomic<uint64_t> m_bossKills = 0;
    std::atomic<uint64_t> m_bossPulls = 0;
    std::atomic<uint64_t> m_bossesNotAvailable = 0;
    std::array<std::atomic<uint64_t>, static_cast<size_t>(Bots::GiveUp::Count)> m_giveUps{};
    std::atomic<uint64_t> m_wipesAtBoss = 0;
    std::atomic<uint64_t> m_wipesAtTrash = 0;
    std::atomic<uint64_t> m_wipesWalking = 0;
    std::atomic<uint64_t> m_dungeonsBossesLeft = 0;
    std::atomic<uint64_t> m_leftNearSkipped = 0;
    std::atomic<uint64_t> m_leftWipeLimit = 0;
    std::atomic<uint64_t> m_leftNoPlace = 0;
    std::atomic<uint64_t> m_finishedBossKills = 0;
    std::atomic<uint64_t> m_finishedBossKnown = 0;
    std::atomic<uint64_t> m_leftBossKills = 0;
    std::atomic<uint64_t> m_leftBossKnown = 0;
    std::array<std::atomic<uint64_t>, 15> m_groupTime{};         // index: what the group does, see BotMgr.cpp
    std::array<std::atomic<int64_t>, 16> m_census{};            // index: the bit of BotState::censusMask
    std::array<std::atomic<int64_t>, 4> m_liveVisit{};          // see Totals::liveVisit
    /// what a bot that hunts alone does, see noteSoloTime()
    enum class SoloTime : uint8_t
    {
        Looking,
        Fight,
        Approach,
        Rest,
        Dead,
        Running,
        Errand,
        Ground,
        Quest,
        Count
    };
    std::array<std::atomic<uint64_t>, static_cast<size_t>(SoloTime::Count)> m_soloTime{};   // ms since the last line in the log

    std::atomic<uint64_t> m_goalsFailed = 0;
    std::atomic<uint64_t> m_idleActivities = 0;
    std::array<std::atomic<uint64_t>, 5> m_endedVisits{};       // see Totals::endedVisits
    std::array<std::atomic<int64_t>, 2> m_gateMissing{};        // index: dungeons, raids
    std::array<std::atomic<uint64_t>, 3> m_bossFirstDeaths{};   // index: tank, healer, damage
    std::atomic<uint64_t> m_placesSkipped = 0;
    std::atomic<uint64_t> m_dungeonsFinished = 0;
    std::atomic<uint64_t> m_dungeonsGivenUp = 0;
    std::atomic<uint64_t> m_bgQueues = 0;
    std::atomic<uint64_t> m_bgEntries = 0;
    std::atomic<uint64_t> m_pvpKills = 0;
    std::atomic<uint64_t> m_packets = 0;
    std::atomic<uint64_t> m_packetBytes = 0;

    // self check of the visibility: units next to a bot, and those of them its client was not told about
    std::atomic<uint64_t> m_visibilityChecked = 0;
    std::atomic<uint64_t> m_visibilityMissing = 0;
};

#define sBotMgr BotMgr::getInstance()
