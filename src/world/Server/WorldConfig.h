/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <vector>
#include "Platform/SymbolVisibility.hpp"

#include <string>
#include <cstdint>

enum WorldConfigRates : uint8_t
{
    RATE_HEALTH = 0,    // health
    RATE_POWER1,        // mana
    RATE_POWER2,        // rage
    RATE_POWER3,        // focus
    RATE_POWER4,        // energy
    //RATE_POWER5,
    //RATE_POWER6,
    RATE_POWER7,        // runic power
    RATE_DROP0,         // quality level
    RATE_DROP1,
    RATE_DROP2,
    RATE_DROP3,
    RATE_DROP4,
    RATE_DROP5,
    RATE_DROP6,
    RATE_MONEY,
    RATE_XP,
    RATE_RESTXP,
    RATE_QUESTXP,
    RATE_EXPLOREXP,
    RATE_HONOR,
    RATE_QUESTREPUTATION,
    RATE_KILLREPUTATION,
    RATE_SKILLCHANCE,
    RATE_SKILLRATE,
    RATE_ARENAPOINTMULTIPLIER2X,
    RATE_ARENAPOINTMULTIPLIER3X,
    RATE_ARENAPOINTMULTIPLIER5X,
    RATE_VEHICLES_POWER_REGEN,
    RATE_CREATURE_AGGRO,
    MAX_RATES
};

enum WorldConfigIntRates
{
    INTRATE_SAVE = 0,
    INTRATE_COMPRESSION,
    INTRATE_PVPTIMER,
    MAX_INTRATES
};

class SERVER_DECL WorldConfig
{
public:
    WorldConfig();
    ~WorldConfig();

    void loadWorldConfigValues(bool reload = false);
    void applyExpansionLevelCap();

    // world.conf - Mysql Database Section
    struct WorldDatabaseSettings
    {
        std::string host;
        std::string user;
        std::string password;
        std::string dbName;
        int port;
        int connections;
        bool isLegacyAuth;
    } worldDb;

    struct CharacterDatabaseSettings
    {
        std::string host;
        std::string user;
        std::string password;
        std::string dbName;
        int port;
        int connections;
        bool isLegacyAuth;
    } charDb;

    // world.conf - LogonServer Settings
    struct LogonServerSettings
    {
        std::string address;
        int port;
        std::string name;
        int realmCount;
        bool disablePings;
        std::string remotePassword;
    } logonServer;

    // world.conf - Realm1, the realm this world server registers at the logonserver
    struct RealmSettings
    {
        uint32_t id;
        std::string name;
    } realm;

    // world.conf - Listen Config
    struct ListenSettings
    {
        std::string listenHost;
        int listenPort;
    } listen;

    // world.conf - Logger Settings
    struct LoggerSettings
    {
        uint8_t minimumMessageType;
        bool enableOpcodeLog;
        bool enableDbTablesLog;
        bool enableMapLog;
        bool enableMapCellLog;
        bool enableMoveLog;
        bool enableSpellLog;
        bool enableSpellEffectLog;
        bool enableAuraLog;
        bool enableAuraEffectLog;
        bool enableScriptLog;
        bool enableCreatureAiLog;
        bool enableWorldPacketLog;
        std::string extendedLogsDir;
        bool enableCheaterLog;
        bool enableGmCommandLog;
        bool enablePlayerLog;
        bool enableTimeStamp;
        bool enableSqlBanLog;
    } logger;

    // world.conf - Server Settings
    struct ServerSettings
    {
        uint32_t playerLimit;
        std::string messageOfTheDay;
        bool sendStatsOnJoin;
        int gmtTimeZone;
        uint32_t compressionThreshold;
        bool enableAdjustPriority;
        uint32_t mapUnloadTime;
        uint8_t mapCellNumber;
        uint32_t secondsBeforeKickAFKPlayers;
        uint32_t queueUpdateInterval;
        bool enableBreathing;
        bool enableLimitedNames;
        bool useAccountData;
        bool requireGmForCommands;
        bool saveExtendedCharData;
        bool useDeclinedNames = false;
        std::string dataDir;
        uint32_t clientVersion; // Realm1.ClientVersion, expansion id (1 = Vanilla ... 12 = Midnight, 100 = Forever)
    } server;

    // realm id inside the guids of the clients
    uint32_t getGuidRealmId() const;

    uint32_t getPlayerLimit() const;

    void setMessageOfTheDay(std::string motd);
    std::string getMessageOfTheDay() const;

    uint32_t getKickAFKPlayerTime() const;

    // world.conf - Player Settings
    struct PlayerSettings
    {
        int32_t playerStartingLevel;
        uint32_t playerLevelCap;
        uint32_t playerGeneratedInformationByLevelCap;
        uint32_t deathKnightStartTalentPoints;
        bool deathKnightPreReq;
        bool deathKnightLimit;
        uint32_t maxProfessions;
        bool skipCinematics;
        uint8_t enableInstantLogoutForAccessType;
        uint32_t minDualSpecLevel;
        uint32_t minTalentResetLevel;
        bool showAllVendorItems;
        bool isInterfactionChatEnabled;
        bool isInterfactionChannelEnabled;
        bool isInterfactionGroupEnabled;
        bool isInterfactionGuildEnabled;
        bool isInterfactionTradeEnabled;
        bool isInterfactionFriendsEnabled;
        bool isInterfactionMailEnabled;
        bool isInterfactionMiscEnabled;
        bool isCrossoverCharsCreationEnabled;
        bool isGoldCapEnabled;
        uint32_t limitGoldAmount;
        uint32_t startGoldAmount;
        bool deactivateMasterLootNinja;
        bool enablePvPToken;
        uint32_t pvpTokenId;
        uint32_t maxHonorPointsCurrency;
        uint32_t maxJusticePointsCurrency;
    } player;

    // world.conf - Guild Settings
    struct GuildSettings
    {
        uint32_t charterCost;
        bool requireAllSignatures;
        uint32_t maxLevel;
        uint32_t maxMembers;
        uint32_t maxXpPerDay;
        uint32_t maxRepPerWeek;
        bool levelingEnabled;
        uint32_t undeletableLevel;
        uint32_t eventLogCount;
        uint32_t newsLogCount;
        uint32_t bankLogCount;
        uint32_t saveInterval;
    } guild;

    // world.conf - Announce Settings
    struct AnnounceSettings
    {
        std::string announceTag;
        bool enableGmAdminTag;
        bool showNameInAnnounce;
        bool showNameInWAnnounce;
        bool showAnnounceInConsoleOutput;
        int tagColor;
        int tagGmColor;
        int nameColor;
        int msgColor;
    } announce;

    std::string getColorStringForNumber(int color) const;

    // world.conf - GameMaster Settings
    struct GameMasterSettings
    {
        bool isStartOnGmIslandEnabled;
        bool disableAchievements;
        bool listOnlyActiveGms;
        bool hidePermissions;
        bool worldAnnounceOnKickPlayer;
        bool showGmInWhoList;
        std::string gmClientChannelName;
    } gm;

    std::string getGmClientChannelName() const;

    // world.conf - Broadcast Settings
    struct BroadcastSettings
    {
        bool isSystemEnabled;
    } broadcast;

    // world.conf - Rate Settings
    struct RateSettings
    {
        uint32_t arenaQueueDiff;
    } rate;

    float mFloatRates[MAX_RATES];
    uint32_t mIntRates[MAX_INTRATES];

    void setFloatRate(uint32_t index, float value);
    float getFloatRate(uint32_t index) const;

    void setIntRate(uint32_t index, uint32_t value);
    uint32_t getIntRate(uint32_t index) const;

    // world.conf - Corpse Decay Settings
    struct CorpseDecaySettings
    {
        uint32_t normalTimeInSeconds;
        uint32_t rareTimeInSeconds;
        uint32_t eliteTimeInSeconds;
        uint32_t rareEliteTimeInSeconds;
        uint32_t worldbossTimeInSeconds;
    } corpseDecay;

    // world.conf - Terrain & Collision Settings
    struct TerrainCollisionSettings
    {
        bool isCollisionEnabled;
        bool isPathfindingEnabled;
    } terrainCollision;

    // world.conf - Mail Settings
    struct MailSettings
    {
        bool isCostsForGmDisabled;
        bool isCostsForEveryoneDisabled;
        bool isDelayItemsDisabled;
        bool isMessageExpiryDisabled;
        bool isInterfactionMailForGmEnabled;
    } mail;

    // world.conf - Startup Options
    struct StartupSettings
    {
        bool enableMultithreadedLoading;
        bool enableSpellIdDump;
        std::string additionalTableLoads;
    } startup;

    // world.conf - AntiHack Setup
    struct AntiHackSettings
    {
        bool isTeleportHackCheckEnabled;
        bool isSpeedHackCkeckEnabled;
        bool isAntiHackCheckDisabledForGm;
    } antiHack;

    // world.conf - Period Setup
    struct PeriodSettings
    {
        std::string arenaUpdate;
        std::string dailyUpdate;
    } period;

    // world.conf - Chat Settings
    struct ChatSettings
    {
        std::string bannedChannels;
        std::string minimumTalkLevel;
        uint32_t linesBeforeProtection;
        uint32_t secondsBeforeProtectionReset;
        bool enableSendFloodProtectionMessage;
    } chat;

    // world.conf - Remote Console Setup
    struct RemoteConsoleSettings
    {
        bool isEnabled;
        std::string host;
        int port;
    } remoteConsole;

    // world.conf - Dungeon / Instance Setup
    struct InstanceSettings
    {
        bool useGroupLeaderInstanceId;
        bool isRelativeExpirationEnabled;
        int relativeDailyHeroicInstanceResetHour;
        bool checkTriggerPrerequisitesOnEnter;
    } instance;

    // world.conf - World Layering
    struct LayeringSettings
    {
        bool isEnabled;
        uint32_t maxPlayersPerLayer;
        uint32_t minPlayersPerLayer;
        uint32_t changeCooldown;        // seconds
        uint32_t mergeInterval;         // seconds
        std::string mapIds;             // "" = every continent
        uint32_t testLayers;            // testing: extra layers created and removed without players
    } layering;

    // bots.conf - Bots (optional file, without it the server runs no bots)
    struct TestBotSettings
    {
        uint32_t autoSpawn;             // bots that log in when the server has started
        uint32_t maxBots;               // most bots the server runs at once
        bool realistic;                 // spread over the world at matching levels, parties, dungeons, towns
        uint32_t sessionMinutes;        // average play session before a bot logs out for a while, 0: never
        std::vector<uint32_t> onlyMaps; // empty: all maps; else the bots are shared out evenly over these continents
        uint32_t maxLevel;              // highest level of a bot, 0: the level cap of the server

        // what the bots do, in percent
        uint32_t cityPercent;           // of the bots without a party: stand in a city
        uint32_t pvpPercent;            // of the bots without a party: queue for battlegrounds
        uint32_t partyPercent;          // of the blocks of ten bots: hunt as a party
        uint32_t dungeonPercent;        // of the blocks of ten bots: go into a dungeon as a party
        uint32_t raidPercent;           // of the blocks of twenty bots: go into a raid
        uint32_t maxDungeonParties;     // every one is an instance with its own thread
        uint32_t maxRaidParties;
        uint32_t raidSize;

        // how they fight
        bool classPlay;                 // roles and priorities by class; off: every attack spell in turn
        bool talents;                   // talents and specialization for the class and role
        bool routines;                  // attacks in the order of the expansion, class and role
        uint8_t healAtPercent;          // a healer heals a member below this health
        uint8_t bigHealAtPercent;       // ... and takes its strongest heal below this
        uint8_t groupHealAtPercent;     // three members below this: a heal for the whole group
        uint8_t selfHealAtPercent;      // a bot that is no healer heals itself below this
        uint8_t emergencyAtPercent;     // below this a bot uses what keeps it alive
        float casterRange;              // yards a ranged bot keeps to its victim

        // how a group plays a dungeon
        uint8_t pullHealthPercent;      // everybody has this much health before the tank pulls
        uint8_t pullManaPercent;        // ... and every healer this much mana
        uint32_t threatSeconds;         // seconds after the pull in which nobody but the tank does area damage
        uint32_t maxWipes;              // wipes at the same place after which the group gives the dungeon up
        float groupRange;               // yards everybody is within the tank before it pulls
        uint32_t dungeonEvents;         // levers and talks a group tries in a dungeon that does not go on, 0: none

        // how they behave
        uint8_t soloHealthPercent;      // a bot that hunts alone rests below it before the next fight
        uint8_t soloManaPercent;
        float searchRange;              // yards in which a bot looks for something to hunt
        float leashRange;               // yards after which a bot gives a victim up
        bool chatter;                   // says a line now and then
        bool mounted;                   // rides between places

        // what they wear
        bool upgradeGear;               // puts on what is better than its equipment and keeps it when it sells
        bool needOnUpgrades;            // rolls need in a party for what is better, else always greed
        uint32_t gearMinGainPercent;    // an item has to be that much better than the worn one
        uint32_t gearSetKeepPercent;    // ... when the worn one holds a bonus of its set
        uint32_t bagCheckSeconds;       // seconds between two looks through the backpack for better equipment

        // how they get to a far place
        bool publicTransport;           // flight masters, boats, zeppelins and portals; off: a teleport
        bool roads;                     // long ways on foot follow the ground, with elevators; off: straight on
        uint32_t roadThreads;           // threads that look for the ways
        bool knownFlightsOnly;          // flies only to nodes it has been at, as a player
        float walkRange;                // yards up to which a bot goes on foot or on its mount
        uint32_t mountMinGain;          // ms the mount has to save, with the time to get on it
        uint32_t transportWaitSeconds;  // seconds a bot waits at a dock before it gives up
        uint32_t walkSteerAfter;        // ms without getting ahead on foot until a bot steps to the side
        uint32_t walkReplanAfter;       // ... looks for the way again
        uint32_t walkAvoidAfter;        // ... takes another way
        uint32_t walkRetreatAfter;      // ... goes back a little
        uint32_t walkMaxRecoveries;     // tries for one place before it is given up for a while
        bool teleportFallback;          // no route: a teleport; off: the bot stays on its continent

        // the dungeon finder
        bool finderEnabled;             // bots that hunt alone queue for a random dungeon
        uint32_t finderQueuePercent;    // of the bots that hunt alone at a level with a random dungeon
        uint32_t finderAcceptSeconds;   // longest time a bot takes to accept a proposal
        uint32_t finderMaxQueueMinutes; // a bot leaves the queue after this time
        uint32_t finderMaxDungeonMinutes; // a bot leaves its dungeon after this time
        uint32_t finderMaxGroups;       // most finder dungeons with bots at once
        bool finderFillPlayerGroups;    // bots accept a group with players in it

        // the auction house and the mail
        bool auctionEnabled;            // bots post auctions, buy from the auction house and take their mail
        uint32_t auctionPostMinQuality; // lowest item quality that is posted (trade goods apart)
        float auctionPriceMultiplier;   // buyout = vendor price x this, before the spread
        uint32_t auctionPriceSpreadPercent; // the price moves up or down by up to this
        uint32_t auctionUndercutPercent;    // below the lowest buyout of the same item
        uint32_t auctionMaxPerBot;      // open auctions of one bot in one house
        uint32_t auctionMaxPerHouse;    // open auctions of all bots in one house
        bool auctionBuyUpgrades;        // a bot buys equipment that is better than its own
        uint32_t auctionBuyMaxMoneyPercent; // share of its money a bot pays for it at most
        uint32_t auctionDurationHours;  // 12, 24 or 48

        // the professions
        bool professionsEnabled;        // bots learn professions, gather, skin and craft
        float professionGatherRange;    // yards a bot leaves its way for a herb or an ore vein
        uint32_t professionGatherPercent;   // share of the bots with a gathering profession
        uint32_t professionCraftPercent;    // share of the bots with a crafting profession
        bool professionKeepMaterials;       // what its recipes need is not sold
        uint32_t professionCraftsPerVisit;  // most items a bot makes in one visit to a town
        bool professionHuntReagents;        // a crafter hunts first what drops what it needs
        uint32_t professionSecondaryPercent;    // share of the bots with cooking, first aid and fishing

        // block BotBattle
        bool battleObjectives;          // flags and bases, off: the bots only fight each other
        uint32_t battleHealerPercent;   // share of the bots that can heal and do so in a battleground
        bool battleFollowPlayers;       // queue for what a player of their levels waits for

        // block BotUpkeep
        bool realMounts;                // a mount of its race with its spell; off: a brown horse from level 20 on
        bool flyingMounts;              // ... and a flying mount where a player may use one
        bool buyBags;
        uint32_t bagMoneyPercent;       // share of its money a bot spends on a bag
        uint32_t repairBelowPercent;    // durability below which a bot goes to a town, 0: never for that
        uint32_t hearthBelowPercent;    // ... and uses its hearthstone for it, 0: never

        // block BotProgress
        bool earnedProgress;            // a bot is given nothing: level, spells, equipment and money are earned
        bool trainerTrips;              // it goes to trainers for what it can learn
        float trainerRange;             // yards it goes for that
        uint32_t moneyReservePercent;   // share of its money it does not spend on lessons and a mount
        uint32_t activityMinutes;       // busy this long without getting anything done: something else, 0: never

        // block BotFishing
        bool fishingEnabled;
        uint32_t fishingEveryMinutes;   // minutes between two times a bot fishes
        float fishingSearchRange;       // yards around the bot in which it looks for water
        uint32_t fishingCastsMin;
        uint32_t fishingCastsMax;
        uint32_t fishingAtMaxPercent;   // chance that one that learns nothing more fishes all the same

        bool professionSkinning;        // bots with skinning skin what they killed

        // the quests
        bool questsEnabled;             // bots that hunt alone take quests, do them and hand them in
        uint32_t questPercent;          // share of the bots that hunt alone and quest
        uint32_t questMaxPerBot;        // quests a bot holds at once
        float questGiverRange;          // yards around its hunting ground in which a bot looks for quest givers
        uint32_t questDangerLevels;     // no way past creatures that many levels above the bot, 0: it walks everywhere
        uint32_t questAbandonMinutes;   // a quest without progress for this long is given up

        // playing with players
        bool socialAcceptInvites;       // a free bot accepts the group invitation of a player
        uint32_t socialInvitePercent;   // chance in percent that it does
        float socialFollowDistance;     // yards a bot stays behind the player it follows
        bool socialWhisperCommands;     // the player of its group gives it orders by whisper
        bool socialChatReplies;         // a short answer to a whisper now and then
        uint32_t socialLeaveAfterMinutes;   // minutes without the player on its map before a bot leaves the group

        // what they learn
        bool memoryEnabled;             // bots remember how dungeons, places, grounds, creatures, prices and quests went
        uint32_t memoryLearnRate;       // percent a new outcome counts
        uint32_t memoryExplorePercent;  // share of the decisions made without the memory
        uint32_t memorySaveMinutes;     // minutes between two saves
        bool memoryReset;               // forget everything at the start

        // block BotFood
        bool eatAndDrink;               // a resting bot uses food and drink from its bags
        uint32_t foodCount;             // food a bot carries when it has bought
        uint32_t foodStartStocks;       // full stocks of food and drink a new bot has the money for
        uint32_t drinkCount;            // ... and drink
        uint32_t buyAtCount;            // below this many it buys again
        bool mageConjures;              // a mage makes its own food and water
        bool foodStartItems;            // a bot without food or drink has some when it is seen first
        uint8_t freeRestPercent;        // percent of health and mana a resting bot gets per step without food, 0: none

        // block BotSurvival
        bool survivalEnabled;           // potions, trinkets, racial abilities, running away
        uint8_t survivalHealthPotionPercent;    // below this health a bot uses a potion or a healthstone
        uint8_t survivalManaPotionPercent;      // ... and below this mana a mana potion
        uint32_t survivalStartPotions;  // potions of each kind a bot has when it is seen first
        uint32_t survivalKeepStacks;    // stacks of potions, scrolls and elixirs a bot does not sell
        bool survivalTrinkets;          // uses its trinkets
        bool survivalRacials;           // ... the abilities of its race
        uint8_t survivalRacialHealPercent;      // ... those that heal or protect below this health
        bool survivalBreakControl;      // ends a stun, a fear or a root when it can
        bool survivalBuffItems;         // uses scrolls and elixirs it carries
        bool survivalFlee;              // alone and nearly dead: runs away
        uint8_t survivalFleeHealthPercent;      // ... below this health
        uint8_t survivalFleeEnemyPercent;       // ... and not from a single enemy with less health than this
        uint32_t survivalFleeSeconds;   // ... for this long
        uint32_t survivalFleePauseSeconds;      // ... and not again before this has passed

        // block BotHuman
        bool humanEnabled;              // pauses, breaks, emotes, lines in a group
        uint32_t humanPauseMin;         // ms a bot does nothing after a fight, at least
        uint32_t humanPauseMax;         // ... and at most, 0: no pause
        uint32_t humanBreakMinutes;     // minutes between two breaks of a bot that hunts alone, 0: none
        uint32_t humanBreakMinSeconds;
        uint32_t humanBreakMaxSeconds;
        bool humanEmotes;               // answers the emote of a player
        bool humanPartyChat;            // says something in the group of a player
        std::vector<std::string> humanGreetings;
        std::vector<std::string> humanFarewells;
        std::vector<std::string> humanThanks;
        std::vector<std::string> humanWelcomes;

        // block BotDuel
        uint32_t duelAcceptPercent;     // chance that a bot with time for it accepts a duel
        bool duelChallenge;             // bots challenge other bots
        bool duelChallengePlayers;      // ... and players
        uint32_t duelChallengeMinutes;  // minutes between two challenges of a bot that stands around
    } bots;

    // world.conf - Map Partitioning
    struct PartitioningSettings
    {
        bool isEnabled;
        std::string mapIds;             // "mapId:ColumnsxRows,..."
        uint32_t minPopulationForFanout;
        uint32_t tileGrids;             // grids on one side of a tile (one task)
        uint32_t workerThreads;         // 0 = three quarters of the cores
        bool testAllGridsActive;        // testing: every grid of a partitioned map stays active
        bool updatePlayers;             // the players of a partitioned map are updated in the tasks too
    } partitioning;

    // world.conf - BattleGround settings
    struct BattleGroundSettings
    {
        uint32_t minPlayerCountAlteracValley;
        uint32_t maxPlayerCountAlteracValley;
        uint32_t minPlayerCountArathiBasin;
        uint32_t maxPlayerCountArathiBasin;
        uint32_t minPlayerCountWarsongGulch;
        uint32_t maxPlayerCountWarsongGulch;
        uint32_t minPlayerCountEyeOfTheStorm;
        uint32_t maxPlayerCountEyeOfTheStorm;
        uint32_t minPlayerCountStrandOfTheAncients;
        uint32_t maxPlayerCountStrandOfTheAncients;
        uint32_t minPlayerCountIsleOfConquest;
        uint32_t maxPlayerCountIsleOfConquest;
        uint32_t minPlayerCountTwinPeaks;
        uint32_t maxPlayerCountTwinPeaks;
        uint32_t minPlayerCountBattleForGilneas;
        uint32_t maxPlayerCountBattleForGilneas;
        uint32_t minPlayerCountSilvershardMines;
        uint32_t maxPlayerCountSilvershardMines;
        uint32_t minPlayerCountTempleOfKotmogu;
        uint32_t maxPlayerCountTempleOfKotmogu;
        uint32_t firstRbgHonorValueToday;
        uint32_t firstRbgArenaHonorValueToday;
        uint32_t honorableKillsRbg;
        uint32_t honorableArenaWinRbg;
        uint32_t honorByLosingRbg;
        uint32_t honorByLosingArenaRbg;
        uint32_t xpPerObjectiveKill;
    } bg;

    // world.conf - Arena Settings
    struct ArenaSettings
    {
        int arenaSeason;
        int arenaProgress;
        uint32_t charterCost2v2;
        uint32_t charterCost3v3;
        uint32_t charterCost5v5;
        uint32_t minPlayerCount2V2;
        uint32_t maxPlayerCount2V2;
        uint32_t minPlayerCount3V3;
        uint32_t maxPlayerCount3V3;
        uint32_t minPlayerCount5V5;
        uint32_t maxPlayerCount5V5;
    } arena;

    // world.conf - Limits settings
    struct LimitSettings
    {
        bool isLimitSystemEnabled;
        uint32_t maxAutoAttackDamageCap;
        uint32_t maxSpellDamageCap;
        uint32_t maxHealthCap;
        uint32_t maxManaCap;
        uint32_t maxHonorPoints;
        uint32_t maxArenaPoints;
        bool disconnectPlayerForExceedingLimits;
        bool broadcastMessageToGmOnExceeding;
    } limit;
};
