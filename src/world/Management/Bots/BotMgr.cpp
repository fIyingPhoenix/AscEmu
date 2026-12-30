/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotMgr.hpp"
#include "BotAuction.hpp"
#include "BotCombat.hpp"
#include "BotDungeonFinder.hpp"
#include "BotGear.hpp"
#include "BotProfession.hpp"
#include "BotQuest.hpp"
#include "BotTravel.hpp"
#include "BotWorld.hpp"

#include "Chat/ChatDefines.hpp"
#include "Logging/Logger.hpp"
#include "Management/Battleground/Battleground.hpp"
#include "Management/Battleground/BattlegroundDefines.hpp"
#include "Management/Battleground/BattlegroundMgr.hpp"
#include "Management/Group.h"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/Loot/Loot.hpp"
#include "Management/ObjectMgr.hpp"
#include "Map/Management/MapMgr.hpp"
#include "Map/Maps/BaseMap.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Map/Visibility/SpatialIndex.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Network/WorldPacket.hpp"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Creatures/Creature.h"
#include "Objects/Units/Players/Player.hpp"
#include "Server/DatabaseDefinition.hpp"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Spell/Definitions/SpellEffects.hpp"
#include "Spell/Definitions/SpellFailure.hpp"
#include "Spell/SpellInfo.hpp"
#include "Spell/SpellMgr.hpp"
#include "Storage/MySQLDataStore.hpp"
#include "Storage/MySQLStructures.h"
#include "Utilities/Random.hpp"
#include "Utilities/Strings.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <random>

using namespace Bots;

namespace
{
    struct RaceClass
    {
        uint8_t race;
        uint8_t cls;
    };

    // combinations that exist in every client version, spread over all eight starting zones
    constexpr RaceClass Combos[] =
    {
        { RACE_HUMAN, WARRIOR },   { RACE_ORC, WARRIOR },     { RACE_DWARF, HUNTER },    { RACE_NIGHTELF, DRUID },
        { RACE_UNDEAD, MAGE },     { RACE_TAUREN, SHAMAN },   { RACE_GNOME, WARLOCK },   { RACE_TROLL, PRIEST },
        { RACE_HUMAN, MAGE },      { RACE_ORC, HUNTER },      { RACE_DWARF, PALADIN },   { RACE_NIGHTELF, HUNTER },
        { RACE_UNDEAD, WARLOCK },  { RACE_TAUREN, WARRIOR },  { RACE_GNOME, MAGE },      { RACE_TROLL, MAGE },
        { RACE_HUMAN, PRIEST },    { RACE_ORC, SHAMAN },      { RACE_DWARF, WARRIOR },   { RACE_NIGHTELF, PRIEST },
        { RACE_UNDEAD, PRIEST },   { RACE_TAUREN, DRUID },    { RACE_GNOME, ROGUE },     { RACE_TROLL, SHAMAN },
        { RACE_HUMAN, PALADIN },   { RACE_ORC, WARLOCK },     { RACE_DWARF, PRIEST },    { RACE_NIGHTELF, WARRIOR },
        { RACE_UNDEAD, ROGUE },    { RACE_TAUREN, HUNTER },   { RACE_GNOME, WARRIOR },   { RACE_TROLL, HUNTER },
        { RACE_HUMAN, WARLOCK },   { RACE_ORC, ROGUE },       { RACE_DWARF, ROGUE },     { RACE_NIGHTELF, ROGUE },
        { RACE_UNDEAD, WARRIOR },  { RACE_HUMAN, ROGUE },     { RACE_TROLL, WARRIOR },   { RACE_TROLL, ROGUE },
    };

    constexpr uint32_t ComboCount = static_cast<uint32_t>(sizeof(Combos) / sizeof(Combos[0]));

    constexpr float HomeRange = 50.0f;

    constexpr uint32_t MoveIdChase = 0xB071;
    constexpr uint32_t MoveIdWander = 0xB072;
    constexpr uint32_t MoveIdTravel = 0xB073;

    constexpr uint32_t MountDisplay = 2404;        // a brown horse
    constexpr uint32_t HearthstoneEntry = 6948;
    // better items a bot keeps in its backpack when it sells
    constexpr uint32_t MaxKeptUpgrades = 4;

    // everybody queues for the same battleground, a new one every twenty minutes
    constexpr uint32_t BattlegroundTypes[] = { 2, 3, 7 };  // Warsong Gulch, Arathi Basin, Eye of the Storm


    const char* const Phrases[] =
    {
        "anyone seen the quest giver around here?",
        "lfg, dps here",
        "how do i get to the flight master",
        "selling leather, whisper me",
        "is this mob bugged or is it me",
        "brb",
        "nice, new boots",
        "where does this drop?",
        "need one more for the elite quest",
        "anyone else lagging?",
        "ty",
        "gz!",
        "wts some greens, cheap",
        "which way to the inn",
    };

    Bots::BotWorld s_world;
    Bots::BotTravel s_travel;

    // "Botaaaab": letters only, one name per index
    std::string botName(uint32_t index)
    {
        std::string name = "Bot";
        char letters[5];
        for (int i = 4; i >= 0; --i)
        {
            letters[i] = static_cast<char>('a' + index % 26);
            index /= 26;
        }
        name.append(letters, 5);
        return name;
    }

    bool fightsFromRange(Player const& bot)
    {
        switch (bot.getClass())
        {
            case MAGE:
            case PRIEST:
            case WARLOCK:
            case SHAMAN:
            case DRUID:
                return true;
            default:
                return false;
        }
    }

    void countDown(uint32_t& timer, uint32_t diff)
    {
        timer = timer > diff ? timer - diff : 0;
    }

    float distance2d(LocationVector const& left, LocationVector const& right)
    {
        const float dx = left.x - right.x;
        const float dy = left.y - right.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    bool onContinent(Player& bot)
    {
        WorldMap* map = bot.getWorldMap();
        return map != nullptr && map->getBaseMap() != nullptr && map->getBaseMap()->isWorldMap();
    }
}

BotMgr& BotMgr::getInstance()
{
    static BotMgr mInstance;
    return mInstance;
}

//////////////////////////////////////////////////////////////////////////////////////////
// World thread: characters, sessions, logins

void BotMgr::initialize(uint32_t autoSpawn)
{
    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        if (m_initialized)
            return;

        m_initialized = true;
        m_realistic = worldConfig.bots.realistic;
        m_sessionMinutes = worldConfig.bots.sessionMinutes;
        m_levelCap = worldConfig.player.playerLevelCap != 0 ? worldConfig.player.playerLevelCap : 80;
        if (worldConfig.bots.maxLevel != 0)
            m_levelCap = std::min(m_levelCap, worldConfig.bots.maxLevel);
        setClassPlay(worldConfig.bots.classPlay);

        // a bot that was online when the server stopped would be refused at its next login
        CharacterDatabase.waitExecute("UPDATE characters SET online = 0 WHERE acct >= %u", BotAccountBase);

        if (auto result = CharacterDatabase.query("SELECT guid, acct, mapId, positionX, positionY, level FROM characters WHERE acct >= %u ORDER BY acct", BotAccountBase))
        {
            do
            {
                const auto* fields = result->fetch();
                const uint32_t guidLow = fields[0].asUint32();
                const uint32_t accountId = fields[1].asUint32();

                const uint32_t index = accountId - BotAccountBase;
                if (index >= worldConfig.bots.maxBots)
                    continue;

                if (m_records.size() <= index)
                    m_records.resize(index + 1);

                // one character per bot account
                if (m_records[index].guidLow == 0)
                {
                    Record& record = m_records[index];
                    record.accountId = accountId;
                    record.guidLow = guidLow;
                    record.savedKnown = true;
                    record.savedMap = fields[2].asUint32();
                    record.savedX = fields[3].asFloat();
                    record.savedY = fields[4].asFloat();
                    record.savedLevel = fields[5].asUint32();
                }
            } while (result->nextRow());
        }

        for (uint32_t i = 0; i < m_records.size(); ++i)
            m_records[i].accountId = BotAccountBase + i;

        uint32_t known = 0;
        for (const Record& record : m_records)
            known += record.guidLow != 0 ? 1 : 0;

        if (known != 0 || autoSpawn != 0)
            sLogger.info("TestBots : {} bot characters in the database, {} are started now ({} mode)", known, autoSpawn, m_realistic ? "realistic" : "simple");

        m_logging = autoSpawn != 0;
    }

    if (autoSpawn != 0)
        requestBots(autoSpawn);
}

void BotMgr::requestBots(uint32_t count)
{
    m_logging = true;
    m_requested += std::min(count, worldConfig.bots.maxBots);
}

uint32_t BotMgr::addBots(uint32_t count)
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    if (m_stopped || !m_initialized)
        return 0;

    if (m_realistic && !s_world.isReady())
    {
        s_world.build(m_levelCap);
        if (!s_world.isReady())
            m_realistic = false;
        else if (worldConfig.bots.publicTransport)
            s_travel.build(s_world);

        if (s_world.isReady())
            sBotAuction.build(s_world);

        if (s_world.isReady() && worldConfig.bots.professionsEnabled)
            sBotProfession.build();

        // which quests a bot can do; the lists of all spawns were only kept for this
        if (s_world.isReady())
            sBotQuest.build(s_world, m_levelCap);

        s_world.releaseSpawnLists();
    }

    uint32_t started = 0;
    uint32_t delay = 500;

    const auto startOne = [this, &started, &delay](Record& record)
    {
        // the session of the last run of this bot may still be logging out
        if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
            return;

        record.wanted = true;
        record.loginDelay = delay;
        record.loginWait = 0;
        record.loginRequested = false;
        record.restartIn = 0;
        startSession(record);

        delay += 20;
        ++started;
    };

    for (Record& record : m_records)
    {
        if (started >= count)
            break;

        if (!record.wanted && record.guidLow != 0)
            startOne(record);
    }

    // not enough characters: new ones. Their rows are written by the database threads, so the
    // login waits a few seconds.
    for (uint32_t index = 0; index < worldConfig.bots.maxBots && started < count; ++index)
    {
        if (index >= m_records.size())
        {
            m_records.resize(index + 1);
            m_records[index].accountId = BotAccountBase + index;
        }

        Record& record = m_records[index];
        if (record.wanted || record.guidLow != 0)
            continue;

        if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
            continue;

        const uint32_t before = started;
        startOne(record);
        if (started == before)
            continue;

        WorldSession* session = nullptr;
        {
            std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
            session = record.session;
        }

        // the session is new and belongs to this thread until its character is in the world
        if (session == nullptr || !createCharacter(record, index, session))
        {
            std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
            if (record.session != nullptr)
                record.session->SetLogoutTimer(1);
            record.session = nullptr;
            record.wanted = false;
            --started;
            continue;
        }

        record.loginDelay += 5000;
    }

    return started;
}

void BotMgr::startSession(Record& record)
{
    const uint32_t index = record.accountId - BotAccountBase;

    auto session = std::make_unique<WorldSession>(record.accountId, "TESTBOT" + std::to_string(index), nullptr);
    WorldSession* raw = session.get();

    raw->setBotState(std::make_unique<BotState>());
    raw->SetAccountFlags(0);
    raw->LoadSecurity("0");
    raw->m_lastPing = static_cast<uint32_t>(UNIXTIME);
    for (uint8_t i = 0; i < 8; ++i)
        raw->SetAccountData(i, nullptr, true, 0);

    {
        std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
        record.session = raw;
    }

    record.countedLogin = false;

    sWorld.addGlobalSession(raw);
    sWorld.addSession(std::move(session));
}

bool BotMgr::createCharacter(Record& record, uint32_t index, WorldSession* session)
{
    std::string name = botName(index);
    if (sObjectMgr.getCachedCharacterInfoByName(name) != nullptr)
    {
        sLogger.failure("TestBots : the name {} is taken by a character that is not a bot", name);
        return false;
    }

    // the next combination when this client version does not have the first one
    for (uint32_t attempt = 0; attempt < ComboCount; ++attempt)
    {
        const RaceClass combo = Combos[(index + attempt) % ComboCount];

        Player* newPlayer = sObjectMgr.createPlayer(combo.cls);
        if (newPlayer == nullptr)
            continue;

        CharCreate create{};
        create.name = name;
        create._race = combo.race;
        create._class = combo.cls;
        create.gender = static_cast<uint8_t>(index % 2);

        newPlayer->setSession(session);
        if (!newPlayer->create(create))
        {
            newPlayer->m_isReadyToBeRemoved = true;
            delete newPlayer;
            continue;
        }

        newPlayer->unsetBanned();
        newPlayer->refreshCustomizationsFromLook();
        newPlayer->saveToDB(true);

        auto playerInfo = std::make_unique<CachedCharacterInfo>();
        playerInfo->guid = newPlayer->getGuidLow();
        playerInfo->name = newPlayer->getName();
        playerInfo->cl = newPlayer->getClass();
        playerInfo->race = newPlayer->getRace();
        playerInfo->gender = newPlayer->getGender();
        playerInfo->acct = record.accountId;
        playerInfo->m_Group = nullptr;
        playerInfo->subGroup = 0;
        playerInfo->team = newPlayer->getTeam();
        playerInfo->m_guild = 0;
        playerInfo->guildRank = GUILD_RANK_NONE;
        playerInfo->lastOnline = UNIXTIME;
        sObjectMgr.addCachedCharacterInfo(std::move(playerInfo));

        record.guidLow = newPlayer->getGuidLow();
        record.created = true;
        record.savedKnown = true;
        record.savedMap = newPlayer->GetMapId();
        record.savedX = newPlayer->GetPositionX();
        record.savedY = newPlayer->GetPositionY();

        newPlayer->m_isReadyToBeRemoved = true;
        delete newPlayer;
        return true;
    }

    sLogger.failure("TestBots : no race and class of the bot list can be created on this realm");
    return false;
}

void BotMgr::makePlan(Record& record, uint32_t index)
{
    record.planned = true;
    record.plan = Plan{};

    CachedCharacterInfo const* info = sObjectMgr.getCachedCharacterInfo(record.guidLow);
    if (!m_realistic || info == nullptr)
        return;

    Plan& plan = record.plan;
    plan.teamBit = info->team == TEAM_ALLIANCE ? TeamBitAlliance : TeamBitHorde;

    // Bots.OnlyMaps: the continent of this bot, by turns
    const auto& onlyMaps = worldConfig.bots.onlyMaps;
    const int32_t wantMap = onlyMaps.empty() ? -1 : static_cast<int32_t>(onlyMaps[index % onlyMaps.size()]);
    const uint32_t team = info->team == TEAM_ALLIANCE ? 0 : 1;

    // twenty bots in a row can be the two raid groups (one per side) of a raid
    {
        const uint32_t raidBlock = index / 20;
        std::mt19937 raidRng(raidBlock * 97531u + 7u);
        DungeonSpot const* raid = raidRng() % 100 < worldConfig.bots.raidPercent ? s_world.pickRaid(raidRng) : nullptr;
        if (raid != nullptr)
        {
            const uint32_t partyKey = 1000000 + raidBlock * 2 + team;

            std::lock_guard<std::mutex> partyGuard(m_partyMutex);
            Party& party = m_parties[partyKey];

            const bool isMember = std::find(party.members.begin(), party.members.end(), record.guidLow) != party.members.end();
            if (isMember || (party.members.size() < worldConfig.bots.raidSize && (!party.members.empty() || m_raidParties < worldConfig.bots.maxRaidParties)))
            {
                if (!isMember)
                {
                    if (party.members.empty())
                    {
                        party.leaderGuid = record.guidLow;
                        ++m_raidParties;
                    }

                    party.members.push_back(record.guidLow);
                }

                plan.role = Role::Raid;
                plan.partyKey = partyKey;
                plan.leaderGuid = party.leaderGuid;
                plan.level = raid->level;
                plan.homeMap = raid->outsideMapId;
                plan.home = raid->outside;
                plan.dungeonMap = raid->mapId;
                plan.dungeonEntrance = raid->entrance;
                plan.hasDungeonDoor = raid->hasDoor;
                plan.dungeonDoor = raid->door;
                return;
            }
        }
    }

    // ten bots in a row share a fate: a dungeon party, a hunting party, or each on its own
    const uint32_t block = index / 10;
    std::mt19937 blockRng(block * 2654435761u + 17u);
    const uint32_t blockRoll = blockRng() % 100;

    if (blockRoll < worldConfig.bots.dungeonPercent + worldConfig.bots.partyPercent)
    {
        const bool dungeonBlock = blockRoll < worldConfig.bots.dungeonPercent;
        DungeonSpot const* dungeon = dungeonBlock ? s_world.pickDungeon(blockRng) : nullptr;

        std::mt19937 teamRng(block * 40503u + team * 7919u + 3u);
        GrindSpot const* ground = dungeon == nullptr ? s_world.pickGrind(plan.teamBit, teamRng, onlyMaps.empty() ? -1 : static_cast<int32_t>(onlyMaps[block % onlyMaps.size()])) : nullptr;

        const uint32_t partyKey = block * 2 + team + 1;

        std::lock_guard<std::mutex> partyGuard(m_partyMutex);
        Party& party = m_parties[partyKey];

        const bool isMember = std::find(party.members.begin(), party.members.end(), record.guidLow) != party.members.end();
        const bool newDungeonParty = dungeon != nullptr && party.members.empty();

        if ((isMember || party.members.size() < 5) && (dungeon != nullptr || ground != nullptr) && !(newDungeonParty && m_dungeonParties >= worldConfig.bots.maxDungeonParties))
        {
            if (!isMember)
            {
                if (party.members.empty())
                {
                    party.leaderGuid = record.guidLow;
                    if (dungeon != nullptr)
                        ++m_dungeonParties;
                }

                party.members.push_back(record.guidLow);
            }

            plan.partyKey = partyKey;
            plan.leaderGuid = party.leaderGuid;

            if (dungeon != nullptr)
            {
                plan.role = Role::Dungeon;
                plan.level = dungeon->level;
                plan.homeMap = dungeon->outsideMapId;
                plan.home = dungeon->outside;
                plan.dungeonMap = dungeon->mapId;
                plan.dungeonEntrance = dungeon->entrance;
                plan.hasDungeonDoor = dungeon->hasDoor;
                plan.dungeonDoor = dungeon->door;
            }
            else
            {
                plan.role = Role::Party;
                plan.level = std::min(ground->level + 2, m_levelCap);
                plan.homeMap = ground->mapId;
                plan.home = ground->pos;
            }

            return;
        }
    }

    std::mt19937 rng(index * 2246822519u + 101u);

    // waits in a city for a battleground. Two level brackets, so that the queues fill.
    if (onlyMaps.empty() && rng() % 100 < worldConfig.bots.pvpPercent)
    {
        if (TownSpot const* city = s_world.pickCity(plan.teamBit, rng, wantMap); city != nullptr && !city->points.empty())
        {
            plan.role = Role::Pvp;
            plan.level = rng() % 2 == 0 ? m_levelCap : std::min<uint32_t>(m_levelCap, 75);
            plan.homeMap = city->mapId;
            plan.home = city->points[rng() % city->points.size()];
            plan.cityPoints = city->points;
            return;
        }
    }

    if (rng() % 100 < worldConfig.bots.cityPercent)
    {
        if (TownSpot const* city = s_world.pickCity(plan.teamBit, rng, wantMap); city != nullptr && !city->points.empty())
        {
            plan.role = Role::City;
            // half of the people in a city are at the top level
            plan.level = rng() % 2 == 0 ? m_levelCap : 10 + rng() % (m_levelCap > 10 ? m_levelCap - 9 : 1);
            plan.homeMap = city->mapId;
            plan.home = city->points[rng() % city->points.size()];
            plan.cityPoints = city->points;
            return;
        }
    }

    if (GrindSpot const* ground = s_world.pickGrind(plan.teamBit, rng, wantMap))
    {
        plan.role = Role::Solo;
        plan.level = std::min(ground->level + 2, m_levelCap);
        plan.homeMap = ground->mapId;
        plan.home = ground->pos;
    }
}

void BotMgr::placeCharacter(Record& record)
{
    record.placed = true;

    if (record.plan.role == Role::Simple)
        return;

    Plan const& plan = record.plan;

    if (record.savedKnown && record.savedMap == plan.homeMap)
    {
        const float dx = record.savedX - plan.home.x;
        const float dy = record.savedY - plan.home.y;
        if (dx * dx + dy * dy < 700.0f * 700.0f)
            return;
    }

    // A character that was played before logs in where it stood and travels to its place like
    // a player: by flight master, boat or zeppelin. A new one is put there, and so is one that
    // was saved in an instance. With Bots.OnlyMaps no bot ever is on another continent.
    //
    // A character whose level the plan changes by more than a few levels starts a new life (the
    // settings were changed): where it stood fits its old level, not the new one, and a
    // character of level 8 does not get out of Northrend alive. It is put to its place.
    const bool sameLife = record.savedLevel + 5 >= plan.level && plan.level + 5 >= record.savedLevel;
    if (worldConfig.bots.publicTransport && !record.created && record.savedKnown && sameLife)
    {
        const bool onContinentMap = record.savedMap == 0 || record.savedMap == 1 || record.savedMap == 530 || record.savedMap == 571;
        if (onContinentMap && (record.savedMap == plan.homeMap || worldConfig.bots.onlyMaps.empty()))
            return;
    }

    // The character is offline: it logs in where its row says. A login also puts it into a
    // layer, which a teleport after the login would not do.
    CharacterDatabase.waitExecute("UPDATE characters SET mapId = %u, positionX = %f, positionY = %f, positionZ = %f, instance_id = 0 WHERE guid = %u AND online = 0",
        plan.homeMap, plan.home.x, plan.home.y, plan.home.z + 0.5f, record.guidLow);
}

uint32_t BotMgr::sessionLength(Record const& record) const
{
    // a party stays together
    if (m_sessionMinutes == 0 || (record.plan.role != Role::Solo && record.plan.role != Role::City))
        return 0;

    const uint32_t base = m_sessionMinutes * 60000u;
    return base / 2 + Util::getRandomUInt(base);
}

uint32_t BotMgr::removeBots(uint32_t count)
{
    std::lock_guard<std::recursive_mutex> guard(m_mutex);

    uint32_t removed = 0;
    for (auto itr = m_records.rbegin(); itr != m_records.rend(); ++itr)
    {
        if (count != 0 && removed >= count)
            break;

        if (!itr->wanted)
            continue;

        itr->wanted = false;
        itr->loginRequested = false;
        ++removed;

        // the thread that updates the session logs the character out and deletes the session
        std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
        if (itr->session != nullptr)
            itr->session->SetLogoutTimer(1);
        itr->session = nullptr;
    }

    return removed;
}

uint32_t BotMgr::callBots(Player& caller, uint32_t count)
{
    if (count == 0 || !caller.IsInWorld())
        return 0;

    const uint32_t mapId = caller.GetMapId();
    const uint32_t instanceId = static_cast<uint32_t>(caller.GetInstanceID());
    const uint32_t level = caller.getLevel();
    const uint32_t teamBit = caller.getTeam() == TEAM_ALLIANCE ? TeamBitAlliance : TeamBitHorde;
    const LocationVector centre = caller.GetPosition();

    // Only bots that hunt alone and are of the team of the caller: a party, a raid or a
    // battleground group is not torn apart, and the other team would attack.
    std::vector<uint32_t> candidates;
    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        for (Record const& record : m_records)
        {
            if (record.wanted && record.planned && record.plan.role == Role::Solo && record.plan.teamBit == teamBit)
                candidates.push_back(record.guidLow);
        }
    }

    uint32_t called = 0;
    for (const uint32_t guidLow : candidates)
    {
        if (called >= count)
            break;

        Player* bot = sObjectMgr.getPlayer(guidLow);
        if (bot == nullptr || bot == &caller || !bot->IsInWorld())
            continue;

        WorldMap* map = bot->getWorldMap();
        if (map == nullptr)
            continue;

        // a place on the ground around the caller, the caller itself when there is none
        LocationVector target = centre;
        for (uint8_t attempt = 0; attempt < 4; ++attempt)
        {
            const float angle = Util::getRandomFloat(0.0f, 6.2831853f);
            const float distance = Util::getRandomFloat(4.0f, 40.0f);
            const LocationVector spot(centre.x + std::cos(angle) * distance, centre.y + std::sin(angle) * distance, centre.z + 3.0f, angle);
            const float ground = caller.getMapHeight(spot);
            if (ground > -5000.0f && std::fabs(ground - centre.z) <= 8.0f)
            {
                target = LocationVector(spot.x, spot.y, ground + 0.5f, angle);
                break;
            }
        }

        // the state of a bot belongs to the thread of its map
        map->queueMapTask([map, guidLow, mapId, instanceId, level, target]()
        {
            Player* player = sObjectMgr.getPlayer(guidLow);
            if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || !player->isAlive())
                return;

            // a bot in the air or on a ship finishes that first
            if (player->isOnTaxi() || player->isInFlight() || player->GetTransport() != nullptr)
                return;

            WorldSession* session = player->getSession();
            BotState* state = session != nullptr ? session->getBotState() : nullptr;
            if (state == nullptr)
                return;

            state->travel = TravelState{};
            state->plan.role = Role::Solo;
            state->plan.level = level;
            state->plan.homeMap = mapId;
            state->plan.home = target;
            state->home = target;
            state->hasHome = true;
            state->anchored = true;
            state->travelling = false;
            state->errand = 0;
            state->targetGuid = 0;
            // the level of the caller, with the spells and equipment for it
            state->prepared = false;

            player->safeTeleport(mapId, instanceId, target);
        });

        ++called;
    }

    return called;
}

void BotMgr::onSessionDestroyed(WorldSession const* session)
{
    // called with locks of the world held: only the session mutex here
    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
    for (Record& record : m_records)
    {
        if (record.session == session)
            record.session = nullptr;
    }
}

void BotMgr::shutdown()
{
    sBotAuction.shutdown();
    sBotProfession.shutdown();

    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    m_stopped = true;

    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
    for (Record& record : m_records)
        record.session = nullptr;
}

void BotMgr::update(uint32_t diff)
{
    bool writeLog = false;

    if (const uint32_t requested = m_requested.exchange(0); requested != 0)
    {
        const uint32_t started = addBots(requested);
        sLogger.info("TestBots : {} of {} requested bots started", started, requested);
    }

    // the auctions the bots bought, and what is on offer in the houses they visit
    sBotAuction.update(diff);

    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        if (m_stopped || !m_initialized)
            return;

        for (uint32_t index = 0; index < m_records.size(); ++index)
        {
            Record& record = m_records[index];
            if (!record.wanted || record.guidLow == 0)
                continue;

            // what the session is doing. A session that belongs to a map can be deleted by that
            // map at any time, so nothing of it is touched outside the lock. One that belongs to
            // the world (before the login, between two maps) is only deleted by this thread.
            WorldSession* session = nullptr;
            Player* player = nullptr;
            bool worldOwned = false;
            bool loggingIn = false;
            {
                std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
                session = record.session;
                if (session != nullptr)
                {
                    worldOwned = session->IsGlobalUpdateOwner();
                    player = session->GetPlayer();
                    loggingIn = session->m_loggingInPlayer != nullptr;
                }
            }

            // logged out for a while: back when the old session is gone
            if (session == nullptr)
            {
                if (record.restartIn > diff)
                {
                    record.restartIn -= diff;
                    continue;
                }

                if (sWorld.getSessionByAccountId(record.accountId) != nullptr)
                {
                    record.restartIn = 2000;
                    continue;
                }

                record.loginDelay = 3000;      // the save of the logout is written first
                record.loginWait = 0;
                record.loginRequested = false;
                record.restartIn = 0;
                startSession(record);
                continue;
            }

            if (!record.loginRequested)
            {
                if (record.loginDelay > diff)
                {
                    record.loginDelay -= diff;
                    continue;
                }

                if (!worldOwned)
                    continue;

                if (!record.planned)
                    makePlan(record, index);

                if (!record.placed)
                    placeCharacter(record);

                if (BotState* state = session->getBotState())
                    state->plan = record.plan;

                record.loginDelay = 0;
                record.loginRequested = true;
                record.loginWait = 0;
                record.sessionLeft = sessionLength(record);

                if (player == nullptr && !loggingIn && sObjectMgr.getPlayer(record.guidLow) == nullptr)
                    session->continuePlayerLogin(record.guidLow);

                continue;
            }

            if (player == nullptr)
            {
                // the login did not get through (the character row was not written yet): again
                if (!loggingIn)
                {
                    record.loginWait += diff;
                    if (record.loginWait >= 30000)
                    {
                        record.loginRequested = false;
                        record.loginDelay = 1000;
                    }
                }
                continue;
            }

            record.loginWait = 0;

            if (!record.countedLogin)
            {
                record.countedLogin = true;
                ++m_logins;
            }

            // A change of map or layer waits for the client to say that it has loaded the new
            // world. A bot has no client. Between two maps the session belongs to the world
            // thread, which is this one.
            if (worldOwned)
            {
                if (!player->IsInWorld() && player->isTransferPending() && player->getTeleportState() == Player::TeleportState::PENDING_ACK)
                {
                    WorldPacket noData;
                    session->handleMoveWorldportAckOpcode(noData);
                }
                continue;
            }

            // the end of a play session: out, and back after a break
            if (record.sessionLeft != 0)
            {
                if (record.sessionLeft > diff)
                {
                    record.sessionLeft -= diff;
                }
                // (not out of the queue of the dungeon finder or out of its dungeon: after it)
                else if (!sBotDungeonFinder.isBusy(record.guidLow))
                {
                    record.sessionLeft = 0;
                    record.restartIn = 30000 + Util::getRandomUInt(150000);
                    record.loginRequested = false;
                    ++m_logouts;

                    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
                    if (record.session != nullptr)
                        record.session->SetLogoutTimer(1);
                    record.session = nullptr;
                }
            }
        }

        if (m_logging)
        {
            m_logTimer += diff;
            if (m_logTimer >= 30000)
            {
                m_logTimer = 0;
                writeLog = true;
            }
        }
    }

    if (writeLog)
    {
        const Totals totals = getTotals();
        sLogger.info("TestBots : {} bots, {} in world, kills {}, casts {}, looted items {}, looted copper {}, deaths {}, walks {}, flights {}, transport rides {}, portals {}, teleport fallbacks {}, finder joins {}, finder groups {}, finder dungeons {}",
            totals.bots, totals.inWorld, totals.kills, totals.casts, totals.lootedItems, totals.lootedCopper, totals.deaths, totals.walks,
            totals.flights, totals.transportRides, totals.portals, totals.teleportFallbacks, totals.finderJoins, totals.finderGroups, totals.finderDungeons);

        if (m_realistic && worldConfig.bots.auctionEnabled)
            sLogger.info("TestBots : auction house: auctions posted {}, auctions bought {}, mails taken {}", totals.auctionsPosted, totals.auctionsBought, totals.mailsTaken);

        if (m_realistic && worldConfig.bots.professionsEnabled)
            sLogger.info("TestBots : professions: nodes gathered {}, corpses skinned {}, items crafted {}", totals.nodesGathered, totals.corpsesSkinned, totals.itemsCrafted);

        if (m_realistic && worldConfig.bots.questsEnabled)
            sLogger.info("TestBots : quests: accepted {}, completed {}, abandoned {}", totals.questsAccepted, totals.questsCompleted, totals.questsAbandoned);

        if (m_realistic)
            sLogger.info("TestBots : deaths solo={} city={} party={} dungeon={} raid={} pvp={} | on the way={}",
                m_deathsByRole[1].load(), m_deathsByRole[2].load(), m_deathsByRole[3].load(), m_deathsByRole[4].load(), m_deathsByRole[5].load(),
                m_deathsByRole[6].load(), m_deathsOnTheWay.load());

        if (m_realistic)
            sLogger.info("TestBots : roles solo={} city={} party={} dungeon={} | journeys={} corpseRuns={} townVisits={} chats={} logins={} logouts={} parties={} dungeonEntries={}",
                totals.solo, totals.city, totals.party, totals.dungeon, totals.journeys, totals.corpseRuns, totals.townVisits, totals.chats, totals.logins, totals.logouts,
                totals.partiesFormed, totals.dungeonEntries);

        if (m_realistic)
        {
            // what would go over the network to the clients of the bots, in the last 30 seconds
            const double packetsPerSecond = static_cast<double>(totals.packets - m_lastPackets) / 30.0;
            const double megabitPerSecond = static_cast<double>(totals.packetBytes - m_lastPacketBytes) * 8.0 / 30.0 / 1000000.0;
            m_lastPackets = totals.packets;
            m_lastPacketBytes = totals.packetBytes;

            sLogger.info("TestBots : visibility check: {} units next to bots, {} of them not shown to the bot",
                m_visibilityChecked.exchange(0, std::memory_order_relaxed), m_visibilityMissing.exchange(0, std::memory_order_relaxed));

            sLogger.info("TestBots : more raid={} pvp={} bgQueues={} bgEntries={} pvpKills={} | net packetsPerSec={:.0f} mbitPerSec={:.1f}",
                totals.raid, totals.pvp, totals.bgQueues, totals.bgEntries, totals.pvpKills, packetsPerSecond, megabitPerSecond);
        }

        // how long the maps with players need for one pass of their loop
        std::vector<MapMgr::MapLoad> loads = sMapMgr.takeMapLoads();
        std::erase_if(loads, [](MapMgr::MapLoad const& load) { return load.players == 0 || load.updates == 0; });
        std::sort(loads.begin(), loads.end(), [](MapMgr::MapLoad const& left, MapMgr::MapLoad const& right) { return left.avgMs > right.avgMs; });

        if (!loads.empty())
        {
            float sum = 0.0f;
            float highest = 0.0f;
            uint32_t instances = 0;
            for (const MapMgr::MapLoad& load : loads)
            {
                sum += load.avgMs;
                highest = std::max(highest, load.maxMs);
                if (load.mapId != 0 && load.mapId != 1 && load.mapId != 530 && load.mapId != 571)
                    ++instances;
            }

            sLogger.info("TestBots : load maps={} avgMs={:.2f} worstAvgMs={:.2f} maxMs={:.1f} dungeonMaps={}", loads.size(), sum / static_cast<float>(loads.size()), loads.front().avgMs, highest, instances);

            for (size_t i = 0; i < loads.size() && i < 4; ++i)
            {
                sLogger.info("TestBots : map {} instance {}: {} players, update avg {:.2f} ms, max {:.1f} ms, {} updates",
                    loads[i].mapId, loads[i].instanceId, loads[i].players, loads[i].avgMs, loads[i].maxMs, loads[i].updates);

                // where the time of a pass goes, for the two fullest maps
                if (i < 2)
                {
                    const auto& ms = loads[i].stageMs;
                    sLogger.info("TestBots : stages map {}: players={:.1f} (botAI={:.1f} taskWork={:.1f} leftover={:.1f}) allMoves={:.1f} creatures={:.1f} (taskWork={:.1f} critical={:.1f} lockWait={:.1f} moves={:.1f} leftover={:.1f}) awareness={:.1f} visibility={:.1f} sessions={:.1f} objects={:.1f} pets={:.1f} pre={:.1f} tail={:.1f}",
                        loads[i].mapId, ms[3], ms[14], ms[16], ms[17], ms[15], ms[1], ms[9], ms[12], ms[13], ms[10], ms[11], ms[6], ms[7], ms[5], ms[2], ms[4], ms[0], ms[8]);
                }
            }
        }
    }
}

Totals BotMgr::getTotals() const
{
    Totals totals;
    totals.kills = m_kills.load();
    totals.casts = m_casts.load();
    totals.lootedItems = m_lootedItems.load();
    totals.lootedCopper = m_lootedCopper.load();
    totals.deaths = m_deaths.load();
    totals.walks = m_walks.load();
    totals.journeys = m_journeys.load();
    totals.corpseRuns = m_corpseRuns.load();
    totals.townVisits = m_townVisits.load();
    totals.chats = m_chats.load();
    totals.logins = m_logins.load();
    totals.logouts = m_logouts.load();
    totals.partiesFormed = m_partiesFormed.load();
    totals.dungeonEntries = m_dungeonEntries.load();
    totals.bgQueues = m_bgQueues.load();
    totals.bgEntries = m_bgEntries.load();
    totals.pvpKills = m_pvpKills.load();
    totals.flights = s_travel.flights();
    totals.transportRides = s_travel.rides();
    totals.portals = s_travel.portals();
    totals.teleportFallbacks = s_travel.fallbacks();

    const FinderTotals finder = sBotDungeonFinder.getTotals();
    totals.finderJoins = finder.joins;
    totals.finderGroups = finder.groups;
    totals.finderDungeons = finder.dungeons;

    const AuctionTotals auction = sBotAuction.getTotals();
    totals.auctionsPosted = auction.posted;
    totals.auctionsBought = auction.bought;
    totals.mailsTaken = auction.mails;

    const ProfessionTotals profession = sBotProfession.getTotals();
    totals.nodesGathered = profession.gathered;
    totals.corpsesSkinned = profession.skinned;
    totals.itemsCrafted = profession.crafted;

    const QuestTotals quest = sBotQuest.getTotals();
    totals.questsAccepted = quest.accepted;
    totals.questsCompleted = quest.completed;
    totals.questsAbandoned = quest.abandoned;
    totals.packets = m_packets.load();
    totals.packetBytes = m_packetBytes.load();

    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    std::lock_guard<std::recursive_mutex> guard(m_mutex);
    std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
    for (const Record& record : m_records)
    {
        if (!record.wanted)
            continue;

        ++totals.bots;

        switch (record.plan.role)
        {
            case Role::Solo:    ++totals.solo; break;
            case Role::City:    ++totals.city; break;
            case Role::Party:   ++totals.party; break;
            case Role::Dungeon: ++totals.dungeon; break;
            case Role::Raid:    ++totals.raid; break;
            case Role::Pvp:     ++totals.pvp; break;
            default: break;
        }

        if (record.session == nullptr)
            continue;

        if (BotState const* state = record.session->getBotState(); state != nullptr && state->lastUpdate.load() + 5 >= now)
            ++totals.inWorld;
    }

    return totals;
}

std::vector<std::string> BotMgr::describeDistribution() const
{
    std::map<std::pair<uint32_t, int32_t>, uint32_t> perMap;
    const uint32_t now = static_cast<uint32_t>(UNIXTIME);

    {
        std::lock_guard<std::recursive_mutex> guard(m_mutex);
        std::lock_guard<std::mutex> sessionGuard(m_sessionMutex);
        for (const Record& record : m_records)
        {
            if (record.session == nullptr)
                continue;

            if (BotState const* state = record.session->getBotState(); state != nullptr && state->lastUpdate.load() + 5 >= now)
                ++perMap[{ state->mapId.load(), state->instanceId.load() }];
        }
    }

    std::vector<std::string> lines;
    for (const auto& [where, count] : perMap)
    {
        lines.push_back("map " + std::to_string(where.first) + " instance " + std::to_string(where.second) + ": " + std::to_string(count) + " bots");
        if (lines.size() >= 40)
        {
            lines.push_back("... and " + std::to_string(perMap.size() - lines.size()) + " more maps");
            break;
        }
    }

    return lines;
}

BotMgr::Party BotMgr::partyOf(uint32_t partyKey) const
{
    std::lock_guard<std::mutex> partyGuard(m_partyMutex);
    const auto itr = m_parties.find(partyKey);
    return itr != m_parties.end() ? itr->second : Party{};
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread: what a bot does

void BotMgr::updateBot(Player& bot, BotState& state, uint32_t diff)
{
    if (!bot.IsInWorld() || bot.getSession() == nullptr || bot.getWorldMap() == nullptr)
        return;

    state.mapId = bot.GetMapId();
    state.instanceId = bot.GetInstanceID();
    state.lastUpdate = static_cast<uint32_t>(UNIXTIME);

    // the time of the decisions of the bots, for the load numbers of the map
    struct AiTimer
    {
        WorldMap* map;
        std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        ~AiTimer() { map->addStageMicros(WorldMap::STAGE_BOT_AI, static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count())); }
    } const aiTimer{ bot.getWorldMap() };

    // Self check of the visibility, now and then: everything that stands next to the bot and
    // that it may see has to be known to its client. The numbers go to the log.
    thread_local uint32_t s_visibilityCheck = 0;
    if (++s_visibilityCheck % 400 == 0 && bot.isAlive())
    {
        thread_local std::vector<Creature*> s_near;
        thread_local std::vector<Player*> s_nearPlayers;
        s_near.clear();
        s_nearPlayers.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), 60.0f, s_near);
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Player>(bot.GetPosition(), 60.0f, s_nearPlayers);

        uint32_t checked = 0;
        uint32_t missing = 0;
        const auto check = [&](Unit* unit)
        {
            if (unit == nullptr || unit == &bot || !unit->IsInWorld() || !bot.canSee(unit))
                return;

            ++checked;
            if (!bot.seesGuid(unit->GetNewGUID()))
                ++missing;
        };

        for (Creature* creature : s_near)
            check(creature);
        for (Player* player : s_nearPlayers)
            check(player);

        m_visibilityChecked.fetch_add(checked, std::memory_order_relaxed);
        m_visibilityMissing.fetch_add(missing, std::memory_order_relaxed);
    }

    countDown(state.wanderTimer, diff);
    countDown(state.moveTimer, diff);
    countDown(state.lootTimer, diff);
    countDown(state.healTimer, diff);
    countDown(state.potionTimer, diff);

    if (state.thinkTimer > diff)
    {
        state.thinkTimer -= diff;
        return;
    }

    // not all bots in the same update
    const uint32_t thinkTime = 400 + Util::getRandomUInt(200);
    state.thinkTimer = thinkTime;

    // Now and then, and right after it has looted, the bot looks for better equipment in its
    // backpack. In a fight the look is put off to the next think.
    countDown(state.gearTimer, thinkTime);
    if (state.gearTimer == 0 && worldConfig.bots.upgradeGear && bot.isAlive() && !bot.isInCombat())
    {
        state.gearTimer = worldConfig.bots.bagCheckSeconds * 1000 + Util::getRandomUInt(5000);
        Bots::upgradeGear(bot, state.combatRole);
    }

    if (state.plan.role == Role::Simple)
        updateSimple(bot, state, thinkTime);
    else
        updateRealistic(bot, state, thinkTime);
}

void BotMgr::updateSimple(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (!state.hasHome)
    {
        state.home = bot.GetPosition();
        state.hasHome = true;
    }

    // dead: wait a moment, then stand up where it fell
    if (!bot.isAlive())
    {
        if (state.deadTimer == 0)
        {
            ++m_deaths;
            ++m_deathsByRole[static_cast<size_t>(state.plan.role)];
            bot.eventAttackStop();
            state.targetGuid = 0;
            state.lootGuid = 0;
        }

        state.deadTimer += thinkTime;
        if (state.deadTimer >= 4000)
        {
            bot.setResurrect();
            state.deadTimer = 0;
        }
        return;
    }
    state.deadTimer = 0;

    if (grindStep(bot, state, true, false))
        return;

    wander(bot, state);
}

void BotMgr::updateRealistic(Player& bot, BotState& state, uint32_t thinkTime)
{
    countDown(state.homeTimer, thinkTime);
    countDown(state.travelTimer, thinkTime);
    countDown(state.errandTimer, thinkTime);
    countDown(state.bagTimer, thinkTime);
    countDown(state.chatTimer, thinkTime);
    countDown(state.idleTimer, thinkTime);
    countDown(state.partyTimer, thinkTime);
    countDown(state.enterTimer, thinkTime);
    countDown(state.roleTimer, thinkTime);
    countDown(state.upkeepTimer, thinkTime);

    if (handleDeath(bot, state, thinkTime))
    {
        // a journey starts over from where the bot comes back to life
        if (!state.hasHome && !bot.isOnTaxi())
            state.travel = TravelState{};

        return;
    }

    Plan const& plan = state.plan;

    // once per session: the level of the place, the spells and equipment for it
    if (!state.prepared)
    {
        if (bot.isInCombat())
        {
            grindStep(bot, state, false, false);
            return;
        }

        if (bot.getLevel() != plan.level)
            s_world.prepareCharacter(bot, plan.level);

        // its professions, with the skill and the recipes of its level
        sBotProfession.prepare(bot, state);

        // logs in rested, whatever state it was saved in
        bot.setHealth(bot.getMaxHealth());
        if (bot.getPowerType() == POWER_TYPE_MANA)
            bot.setPower(POWER_TYPE_MANA, bot.getMaxPower(POWER_TYPE_MANA));

        state.prepared = true;
        state.spellLevel = 0;
        state.travelTimer = 120000 + Util::getRandomUInt(480000);
        state.chatTimer = 30000 + Util::getRandomUInt(600000);
        state.bagTimer = 30000;
    }

    // (a bot that is still on its way to its city does not queue: a battleground would take
    // it out of a flight or off a ship)
    if (plan.role == Role::Pvp && (state.hasHome || !worldConfig.bots.publicTransport) && updatePvp(bot, state, thinkTime))
        return;

    // not where it belongs (the first login of a character that was somewhere else)
    const bool inDungeon = (plan.role == Role::Dungeon || plan.role == Role::Raid) && bot.GetMapId() == plan.dungeonMap;
    if (!state.hasHome)
    {
        // a journey that has begun is made to its end: a flight passes over many places
        const bool onJourney = worldConfig.bots.publicTransport && s_travel.isActive(state.travel);
        if (inDungeon || (!onJourney && bot.GetMapId() == plan.homeMap && distance2d(bot.GetPosition(), plan.home) < 1500.0f))
        {
            state.travel = TravelState{};
            state.home = bot.GetPosition();
            state.hasHome = true;
        }
        else
        {
            goHome(bot, state, thinkTime);
            return;
        }
    }

    // Sits down to eat and drink like a player after a fight. Food gives back about four
    // percent of health and mana with every bite.
    if (state.sitting)
    {
        if (!bot.isInCombat() && state.eating)
        {
            const bool usesMana = bot.getPowerType() == POWER_TYPE_MANA;
            if (bot.getHealthPct() < 90 || (usesMana && bot.getPowerPct(POWER_TYPE_MANA) < 85))
            {
                bot.setHealth(std::min(bot.getMaxHealth(), bot.getHealth() + bot.getMaxHealth() / 25 + 1));
                if (usesMana)
                    bot.setPower(POWER_TYPE_MANA, std::min(bot.getMaxPower(POWER_TYPE_MANA), bot.getPower(POWER_TYPE_MANA) + bot.getMaxPower(POWER_TYPE_MANA) / 25 + 1));
                return;
            }
        }

        // a bot that sits in a city gets up when its pause is over
        if (!bot.isInCombat() && !state.eating && state.idleTimer != 0)
        {
            chatter(bot, state);
            return;
        }

        state.eating = false;
        setSitting(bot, state, false);
    }
    else if (!bot.isInCombat() && state.targetGuid == 0
        && (bot.getHealthPct() < 60 || (bot.getPowerType() == POWER_TYPE_MANA && bot.getPowerPct(POWER_TYPE_MANA) < 30)))
    {
        if (!bot.movespline->Finalized())
            bot.stopMoving();

        setMounted(bot, state, false);
        state.eating = true;
        setSitting(bot, state, true);
        return;
    }

    if (isClassPlay())
    {
        if (state.roleTimer == 0)
        {
            state.roleTimer = 10000;
            updateCombatRole(bot, state);
        }

        // a cast from the last look (a heal, a resurrection) is not walked out of
        if (!bot.isInCombat() && state.targetGuid == 0 && !state.sitting && bot.isCastingSpell())
            return;

        // between the fights: stance, buffs, pet, heals for the party, a resurrection
        if (state.upkeepTimer == 0 && !bot.isInCombat() && state.targetGuid == 0 && !state.sitting && !state.mounted)
        {
            state.upkeepTimer = 3000;

            if (state.book.level != bot.getLevel())
                Bots::buildSpellBook(bot, state.book);

            const UpkeepResult result = Bots::castUpkeep(bot, state);
            if (result == UpkeepResult::Cast)
            {
                ++m_casts;
                state.upkeepTimer = 1500;
                return;
            }

            // stands still now, the cast comes with the next decision
            if (result == UpkeepResult::Waiting)
            {
                state.upkeepTimer = 0;
                return;
            }
        }
    }

    // The dungeon finder: the queue, the offered group, the way in and out. In the dungeon
    // the plan of the bot is the plan of a dungeon party, see BotDungeonFinder.hpp.
    if (sBotDungeonFinder.step(bot, state, thinkTime))
        return;

    switch (plan.role)
    {
        case Role::Solo:
            updateSolo(bot, state, thinkTime, true);
            break;

        case Role::City:
        case Role::Pvp:
            updateCity(bot, state);
            break;

        case Role::Party:
            if (plan.leaderGuid == bot.getGuidLow())
            {
                if (state.partyTimer == 0)
                {
                    state.partyTimer = 10000;
                    formParty(bot, state);
                }
                updateSolo(bot, state, thinkTime, false);
            }
            else if (Player* leader = playerOnSameMap(bot, plan.leaderGuid))
            {
                updateMember(bot, state, *leader);
            }
            else
            {
                // the leader is not here (yet): hunt on the spot
                if (!grindStep(bot, state, true, false))
                    wander(bot, state);
            }
            break;

        case Role::Dungeon:
        case Role::Raid:
            if (plan.leaderGuid == bot.getGuidLow())
                updateDungeonLeader(bot, state, thinkTime);
            else
                updateDungeonMember(bot, state, thinkTime);
            break;

        default:
            break;
    }
}

bool BotMgr::handleDeath(Player& bot, BotState& state, uint32_t thinkTime)
{
    if (bot.isAlive())
    {
        state.deadTimer = 0;
        state.ghostTimer = 0;
        state.repopAsked = false;
        state.bgSpiritAsked = false;
        return false;
    }

    // saved dead when the server stopped: up again, this is not a death of this run
    if (!state.prepared && state.deadTimer == 0)
    {
        bot.setResurrect();
        return true;
    }

    if (state.deadTimer == 0)
    {
        ++m_deaths;
        ++m_deathsByRole[static_cast<size_t>(state.plan.role)];
        if (!state.hasHome)
            ++m_deathsOnTheWay;
        bot.eventAttackStop();
        state.targetGuid = 0;
        state.lootGuid = 0;
        state.travelling = false;
        state.errand = 0;
        setMounted(bot, state, false);
        state.sitting = false;
    }

    state.deadTimer += thinkTime;

    // in a battleground: to the graveyard, where the spirit guide brings everybody back
    // every half minute
    if (Battleground* battleground = bot.getBattleground())
    {
        if (battleground->isArena())
            return true;

        if (!battleground->hasStarted() || battleground->hasEnded() || state.deadTimer > 75000)
        {
            if (state.deadTimer >= 5000)
                bot.setResurrect();
            return true;
        }

        if (bot.getDeathState() == JUST_DIED)
        {
            if (state.deadTimer >= 2000 && !state.repopAsked)
            {
                state.repopAsked = true;

                WorldMap* map = bot.getWorldMap();
                const uint32_t guidLow = bot.getGuidLow();
                map->queueMapTask([map, guidLow]()
                {
                    Player* player = sObjectMgr.getPlayer(guidLow);
                    if (player != nullptr && player->IsInWorld() && player->getWorldMap() == map && player->getDeathState() == JUST_DIED)
                        player->repopRequest();
                });
            }
            return true;
        }

        if (!state.bgSpiritAsked)
        {
            state.bgSpiritAsked = true;
            battleground->queueAtNearestSpiritGuide(&bot, nullptr);
        }
        return true;
    }

    // Class play: a member of the party that stands next to the body casts its resurrection,
    // the bot takes it where it lies. Without one, or when it takes too long, as before.
    if (isClassPlay() && bot.getDeathState() == JUST_DIED)
    {
        if (bot.getResurrecterGuid() != 0)
        {
            // no place to be brought to was set with the offer
            bot.setResurrecterGuid(0);
            bot.resurrect();
            return true;
        }

        if (state.deadTimer < 25000 && Bots::hasResurrectorNear(bot, state))
            return true;
    }

    // in a dungeon somebody of the party brings it back
    if (!onContinent(bot))
    {
        if (state.deadTimer >= 8000)
            bot.setResurrect();
        return true;
    }

    if (bot.getDeathState() == JUST_DIED)
    {
        if (state.deadTimer >= 3000 && !state.repopAsked)
        {
            // releases the spirit: a corpse stays and the ghost stands at the graveyard. It moves
            // the player, so it runs between two updates of the map.
            state.repopAsked = true;

            WorldMap* map = bot.getWorldMap();
            const uint32_t guidLow = bot.getGuidLow();
            map->queueMapTask([map, guidLow]()
            {
                Player* player = sObjectMgr.getPlayer(guidLow);
                if (player != nullptr && player->IsInWorld() && player->getWorldMap() == map && player->getDeathState() == JUST_DIED)
                    player->repopRequest();
            });
        }
        else if (state.deadTimer >= 30000)
        {
            bot.setResurrect();
        }
        return true;
    }

    // a ghost: back to the corpse
    if (state.ghostTimer == 0)
    {
        state.ghostLastPos = bot.GetPosition();
        state.ghostStuckTimer = 0;
    }

    state.ghostTimer += thinkTime;

    if (!bot.hasCorpseData() || bot.getCorpseMapId() != bot.GetMapId() || state.ghostTimer > 240000)
    {
        bot.setResurrect();
        return true;
    }

    const LocationVector corpse = bot.getCorpseLocation();
    if (distance2d(bot.GetPosition(), corpse) < 25.0f)
    {
        // the corpse can be taken back half a minute after the death
        if (state.ghostTimer >= 32000)
        {
            bot.resurrect();
            bot.setHealth(bot.getMaxHealth() / 4 * 3);
            ++m_corpseRuns;
        }
        return true;
    }

    travelStep(bot, state, corpse);

    // a ghost that does not get ahead is put next to its corpse
    state.ghostStuckTimer += thinkTime;
    if (state.ghostStuckTimer >= 8000)
    {
        if (distance2d(bot.GetPosition(), state.ghostLastPos) < 5.0f)
            bot.teleport(corpse, bot.getWorldMap());

        state.ghostLastPos = bot.GetPosition();
        state.ghostStuckTimer = 0;
    }

    return true;
}

bool BotMgr::grindStep(Player& bot, BotState& state, bool searchNew, bool elitesToo)
{
    if (state.spellLevel != bot.getLevel())
        rebuildSpells(bot, state);

    const bool classPlay = isClassPlay();
    if (classPlay && state.book.level != bot.getLevel())
        Bots::buildSpellBook(bot, state.book);

    // low on health: a healing spell on itself, when it has one (class play: see castInFight())
    if (!classPlay && bot.getHealthPct() < 40 && state.healTimer == 0 && !bot.isCastingSpell())
    {
        for (SpellInfo const* spell : state.healSpells)
        {
            if (bot.castSpell(&bot, spell, false) == SPELL_CAST_SUCCESS)
            {
                ++m_casts;
                state.healTimer = 6000;
                return true;
            }
        }
        state.healTimer = 2000;
    }

    // a healing potion when it gets close, once a minute
    if (bot.getHealthPct() < 35 && state.potionTimer == 0 && bot.isInCombat())
    {
        state.potionTimer = 40000;
        bot.setHealth(std::min(bot.getMaxHealth(), bot.getHealth() + bot.getMaxHealth() / 2));
    }

    Unit* victim = state.targetGuid != 0 ? bot.getWorldMapUnit(state.targetGuid) : nullptr;
    if (victim != nullptr && victim->isDead())
    {
        if (victim->isCreature() && victim->isTaggedByPlayerOrItsGroup(&bot))
        {
            ++m_kills;
            sBotProfession.onKill(bot, state, *static_cast<Creature*>(victim));
            if (static_cast<Creature*>(victim)->HasLootForPlayer(&bot))
            {
                state.lootGuid = victim->getGuid();
                state.lootTimer = 15000;
            }
        }
        else if (victim->isPlayer())
        {
            ++m_pvpKills;
        }
        victim = nullptr;
    }
    else if (victim != nullptr && (!bot.isValidAttackableTarget(victim) || bot.CalcDistance(victim) > worldConfig.bots.leashRange))
    {
        victim = nullptr;
    }

    if (victim == nullptr && state.targetGuid != 0)
    {
        state.targetGuid = 0;
        bot.eventAttackStop();
        bot.setTargetGuid(0);
    }

    if (victim == nullptr)
    {
        if (state.lootGuid != 0 && !bot.isInCombat() && tryLoot(bot, state))
            return true;

        // a node on the way, the hide of what was killed: before the next creature
        if (!bot.isInCombat() && sBotProfession.gatherStep(bot, state))
        {
            setSitting(bot, state, false);
            setMounted(bot, state, false);
            return true;
        }

        victim = findTarget(bot, !searchNew, elitesToo);
        if (victim != nullptr)
            state.targetGuid = victim->getGuid();
    }

    if (victim == nullptr)
        return false;

    setSitting(bot, state, false);
    setMounted(bot, state, false);
    if (classPlay)
        fightClassPlay(bot, state, *victim);
    else
        fight(bot, state, *victim);
    return true;
}

void BotMgr::updateSolo(Player& bot, BotState& state, uint32_t /*thinkTime*/, bool errands)
{
    // Its quests: to the giver, to where the creatures of a quest live, to who takes the quest.
    // Asked before the next creature is picked, else a bot between many creatures never leaves.
    if (errands && state.errand == 0 && !state.travelling && !state.anchored && state.targetGuid == 0 && state.lootGuid == 0
        && !bot.isInCombat() && sBotQuest.step(bot, state))
        return;

    // on the road only what attacks is fought
    if (grindStep(bot, state, !state.travelling, false))
        return;

    if (state.travelling)
    {
        setMounted(bot, state, true);

        if (!travelStep(bot, state, state.travelTarget))
            return;

        state.travelling = false;
        setMounted(bot, state, false);
        state.home = bot.GetPosition();

        if (state.errand == 1)
        {
            // in the town: a crafter works first, what it makes is sold with the rest
            state.errand = 4;
            sBotProfession.beginVisit(bot, state);
        }
        else
        {
            state.errand = 0;
            ++m_journeys;
        }
        return;
    }

    if (state.errand == 4)
    {
        if (sBotProfession.craftStep(bot, state))
            return;

        // the auction house and the mailbox when there are any, then sell, repair, look around
        if (!sBotAuction.beginVisit(bot, state))
            sellAndRepair(bot);

        ++m_townVisits;
        state.errand = 2;
        state.errandTimer = 20000 + Util::getRandomUInt(40000);
        return;
    }

    if (state.errand == 2)
    {
        // what the auction house did not take goes to the vendor
        if (state.auction.stage != AuctionStage::None)
        {
            if (sBotAuction.step(bot, state))
                return;

            sellAndRepair(bot);
        }

        if (state.errandTimer != 0)
        {
            chatter(bot, state);
            return;
        }

        state.errand = 3;
        state.travelling = true;
        state.travelTarget = state.huntingGround;
        return;
    }

    if (errands && state.bagTimer == 0)
    {
        state.bagTimer = 30000;

        if (usedBackpackSlots(bot) >= 12)
        {
            if (TownSpot const* town = s_world.nearestTown(bot.GetMapId(), bot.GetPosition(), state.plan.teamBit, 2500.0f))
            {
                state.errand = 1;
                state.huntingGround = state.home;
                state.travelling = true;
                state.travelTarget = town->points.empty() ? town->pos : town->points[Util::getRandomUInt(static_cast<uint32_t>(town->points.size()) - 1)];
                return;
            }

            // no town in reach: the junk is thrown away
            sellAndRepair(bot);
        }
    }

    // the creatures here are known by now: on to the next place
    if (state.travelTimer == 0 && !state.anchored)
    {
        state.travelTimer = 240000 + Util::getRandomUInt(480000);

        std::mt19937 rng(Util::getRandomUInt(0x7FFFFFFF));
        if (GrindSpot const* next = s_world.pickGrindNear(bot.GetMapId(), bot.GetPosition(), bot.getLevel(), state.plan.teamBit, rng))
        {
            state.travelling = true;
            state.travelTarget = next->pos;
            return;
        }
    }

    chatter(bot, state);
    wander(bot, state);
}

void BotMgr::updateCity(Player& bot, BotState& state)
{
    if (grindStep(bot, state, false, false))
        return;

    if (state.travelling)
    {
        if (travelStep(bot, state, state.travelTarget))
        {
            state.travelling = false;
            state.idleTimer = 15000 + Util::getRandomUInt(75000);
            if (Util::getRandomUInt(4) == 0)
                setSitting(bot, state, true);
        }
        return;
    }

    if (state.idleTimer != 0)
    {
        chatter(bot, state);
        return;
    }

    // now and then a crafter makes something of what it has
    if (state.auction.stage == AuctionStage::None)
    {
        sBotProfession.beginCityVisit(bot, state);
        if (sBotProfession.craftStep(bot, state))
            return;
    }

    // now and then to the auction house and the mailbox of the city, then to a vendor
    if (state.auction.stage != AuctionStage::None || sBotAuction.beginCityVisit(bot, state))
    {
        if (sBotAuction.step(bot, state))
            return;

        sellAndRepair(bot);
    }

    if (state.plan.cityPoints.empty())
        return;

    // to the next vendor, trainer, banker: a few steps beside it
    const LocationVector& point = state.plan.cityPoints[Util::getRandomUInt(static_cast<uint32_t>(state.plan.cityPoints.size()) - 1)];
    state.travelTarget = LocationVector(point.x + Util::getRandomFloat(-4.0f, 4.0f), point.y + Util::getRandomFloat(-4.0f, 4.0f), point.z, 0.0f);
    state.travelling = true;
    setSitting(bot, state, false);
}

void BotMgr::updateMember(Player& bot, BotState& state, Player& leader)
{
    // what the leader fights is fought first
    // (class play: the tank already when the leader picked it, the leader waits for the tank)
    const bool goesFirst = isClassPlay() && state.combatRole == CombatRole::Tank;
    if (state.targetGuid == 0 && (leader.isInCombat() || goesFirst) && leader.getTargetGuid() != 0)
    {
        Unit* target = bot.getWorldMapUnit(leader.getTargetGuid());
        if (target != nullptr && target->isAlive() && bot.isValidAttackableTarget(target) && bot.CalcDistance(target) < worldConfig.bots.leashRange)
            state.targetGuid = target->getGuid();
    }

    if (grindStep(bot, state, false, true))
        return;

    const float distance = bot.CalcDistance(&leader);

    // rides when the leader rides
    setMounted(bot, state, leader.isMounted() && distance > 8.0f);

    if (distance > 250.0f)
    {
        bot.teleport(leader.GetPosition(), bot.getWorldMap());
        return;
    }

    if (distance > 9.0f)
        moveNear(bot, state, leader, 4.0f);
    else
        chatter(bot, state);
}

void BotMgr::updateDungeonLeader(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;
    const bool inside = bot.GetMapId() == plan.dungeonMap;

    if (state.partyTimer == 0)
    {
        state.partyTimer = 10000;
        formParty(bot, state);
    }

    if (inside)
    {
        if (state.dungeonStage != 2)
        {
            state.dungeonStage = 2;
            state.home = bot.GetPosition();
            ++m_dungeonEntries;
        }

        if (grindStep(bot, state, true, true))
            return;

        // nothing left here: on to the next group of creatures
        thread_local std::vector<Creature*> s_ahead;
        s_ahead.clear();
        bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), 150.0f, s_ahead);

        Creature* next = nullptr;
        float nearest = 1000.0f;
        for (Creature* creature : s_ahead)
        {
            if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet() || !bot.isValidAttackableTarget(creature))
                continue;

            if (std::fabs(creature->GetPositionZ() - bot.GetPositionZ()) > 25.0f)
                continue;

            const float distance = bot.CalcDistance(creature);
            if (distance < nearest)
            {
                nearest = distance;
                next = creature;
            }
        }

        if (next != nullptr)
            travelStep(bot, state, next->GetPosition());

        return;
    }

    // outside
    if (state.dungeonStage == 2)
    {
        state.dungeonStage = 0;
        state.dungeonTimer = 0;
    }

    if (grindStep(bot, state, false, false))
        return;

    state.dungeonTimer += thinkTime;

    if (state.dungeonStage == 0)
    {
        // goes in with a party of three or more, or after a while with whoever came
        Group* group = bot.getGroup();
        const bool enough = group != nullptr && group->MemberCount() >= (plan.role == Role::Raid ? 6u : 3u);
        if ((enough && state.dungeonTimer >= 15000) || state.dungeonTimer >= 90000)
        {
            if (state.dungeonTries >= 3)
            {
                // the dungeon does not take this party: it hunts outside like every other party
                if (!grindStep(bot, state, true, false))
                    wander(bot, state);
                return;
            }

            // the last steps are made on foot, the party follows
            if (!walkToDoor(bot, state, thinkTime))
                return;

            state.doorTimer = 0;
            ++state.dungeonTries;
            state.dungeonStage = 1;
            state.dungeonTimer = 0;
            queueTeleport(bot, plan.dungeonMap, 0, plan.dungeonEntrance, true);
        }
        else
        {
            chatter(bot, state);
        }
        return;
    }

    // on the way in: when it did not work, it starts over
    if (state.dungeonTimer >= 60000)
    {
        state.dungeonStage = 0;
        state.dungeonTimer = 0;
    }
}

void BotMgr::updateDungeonMember(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;

    if (Player* leader = playerOnSameMap(bot, plan.leaderGuid))
    {
        updateMember(bot, state, *leader);
        return;
    }

    if (grindStep(bot, state, false, bot.GetMapId() == plan.dungeonMap))
        return;

    // The leader went in: after it, into its instance. The leader is on another map, only
    // where it is gets read here.
    if (bot.GetMapId() != plan.dungeonMap && bot.getGroup() != nullptr && state.enterTimer == 0)
    {
        Player* leader = sObjectMgr.getPlayer(plan.leaderGuid);
        if (leader != nullptr && leader->IsInWorld() && leader->GetMapId() == plan.dungeonMap && leader->GetInstanceID() > 0)
        {
            if (!walkToDoor(bot, state, thinkTime))
                return;

            state.doorTimer = 0;
            state.enterTimer = 30000;
            queueTeleport(bot, plan.dungeonMap, static_cast<uint32_t>(leader->GetInstanceID()), plan.dungeonEntrance, true);
            return;
        }
    }

    chatter(bot, state);
}

bool BotMgr::updatePvp(Player& bot, BotState& state, uint32_t thinkTime)
{
    countDown(state.bgTimer, thinkTime);
    countDown(state.bgQueueTimer, thinkTime);

    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();

    Battleground* battleground = bot.getBattleground();
    if (battleground == nullptr)
    {
        state.bgInside = 0;

        // The queue has a place: what a client answers with "enter battle". It takes the player
        // out of its map, so the map does it between two updates.
        if (bot.getPendingBattleground() != nullptr)
        {
            if (state.bgTimer == 0 && !bot.isInCombat())
            {
                state.bgTimer = 10000 + Util::getRandomUInt(10000);
                map->queueMapTask([map, guidLow]()
                {
                    Player* player = sObjectMgr.getPlayer(guidLow);
                    if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending())
                        return;

                    Battleground* pending = player->getPendingBattleground();
                    if (pending != nullptr && player->getBattleground() == nullptr)
                        pending->portPlayer(player);
                });
            }
            return false;
        }

        // in the city: into the queue, and again when it did not come up for a long time
        if (state.bgQueueTimer == 0 && state.hasHome && onContinent(bot) && bot.isAlive())
        {
            state.bgQueueTimer = 300000 + Util::getRandomUInt(120000);

            constexpr uint32_t typeCount = static_cast<uint32_t>(sizeof(BattlegroundTypes) / sizeof(BattlegroundTypes[0]));
            const uint32_t type = BattlegroundTypes[(static_cast<uint32_t>(UNIXTIME) / 1200) % typeCount];

            sBattlegroundManager.removePlayerFromQueues(&bot);
            sBattlegroundManager.handleBattlegroundJoin(bot.getSession(), type, 0, false);
            ++m_bgQueues;
        }
        return false;
    }

    if (state.bgInside == 0)
    {
        ++m_bgEntries;
        state.bgTimer = 0;
        state.home = bot.GetPosition();
        state.travelling = false;
        state.eating = false;
        setSitting(bot, state, false);
    }

    state.bgInside += thinkTime;

    // on a realm without world PvP the flag is taken away after a while
    if (!bot.isPvpFlagSet())
        bot.setPvpFlag();

    // Over, or long enough: out. Nobody is sent home when a battleground ends, a client leaves
    // with the button of the score board.
    if (battleground->hasEnded() || state.bgInside > 900000)
    {
        if (state.bgTimer == 0 && (state.bgInside > 900000 || !bot.isInCombat()))
        {
            state.bgTimer = 20000;
            state.bgQueueTimer = 30000 + Util::getRandomUInt(60000);
            map->queueMapTask([map, guidLow]()
            {
                Player* player = sObjectMgr.getPlayer(guidLow);
                if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending())
                    return;

                if (Battleground* current = player->getBattleground())
                    current->removePlayer(player, false);
            });
        }
        return true;
    }

    if (!battleground->hasStarted())
    {
        chatter(bot, state);
        return true;
    }

    if (state.targetGuid == 0)
    {
        if (Player* enemy = findEnemyPlayer(bot, 45.0f))
            state.targetGuid = enemy->getGuid();
    }

    if (grindStep(bot, state, false, true))
        return true;

    // nobody here: to where the other side is
    if (Player* enemy = findEnemyPlayer(bot, 2500.0f))
        travelStep(bot, state, enemy->GetPosition());
    else
        wander(bot, state);

    return true;
}

Player* BotMgr::findEnemyPlayer(Player& bot, float range) const
{
    thread_local std::vector<Player*> s_players;
    s_players.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Player>(bot.GetPosition(), range, s_players);

    Player* nearest = nullptr;
    float nearestDistance = range + 1.0f;

    for (Player* player : s_players)
    {
        if (player == nullptr || player == &bot || !player->IsInWorld() || !player->isAlive() || player->getTeam() == bot.getTeam())
            continue;

        if (!bot.isValidAttackableTarget(player))
            continue;

        const float distance = bot.CalcDistance(player);
        if (distance < nearestDistance)
        {
            nearestDistance = distance;
            nearest = player;
        }
    }

    return nearest;
}

void BotMgr::formParty(Player& leader, BotState& state)
{
    const Party party = partyOf(state.plan.partyKey);
    if (party.leaderGuid != leader.getGuidLow())
        return;

    // The same steps as the handler of an accepted invitation. Like there, the member can be
    // on any map.
    for (const uint32_t memberGuid : party.members)
    {
        if (memberGuid == leader.getGuidLow())
            continue;

        Player* member = sObjectMgr.getPlayer(memberGuid);
        if (member == nullptr || !member->IsInWorld() || member->getGroup() != nullptr || member->getTeam() != leader.getTeam())
            continue;

        Group* group = leader.getGroup();
        if (group == nullptr)
        {
            group = sObjectMgr.createGroup();
            if (group == nullptr || !group->AddMember(leader.getPlayerInfo()))
                return;

            ++m_partiesFormed;
        }

        // more than five: a raid group. Once, it rebuilds the subgroups.
        if (state.plan.role == Role::Raid && !group->isRaidGroup())
            group->ExpandToRaid();

        if (group->IsFull())
            return;

        group->AddMember(member->getPlayerInfo());
    }
}

Player* BotMgr::playerOnSameMap(Player& bot, uint32_t guidLow) const
{
    Player* other = sObjectMgr.getPlayer(guidLow);
    if (other == nullptr || other == &bot || !other->IsInWorld() || other->getWorldMap() != bot.getWorldMap())
        return nullptr;

    return other;
}

void BotMgr::queueTeleport(Player& bot, uint32_t mapId, uint32_t instanceId, LocationVector const& position, bool intoInstance)
{
    // A change of map takes the player out of its map. That must not happen in the middle of
    // the update of that player, so the map does it before its next update.
    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();
    const LocationVector target(position.x, position.y, position.z + 0.5f, position.o);

    map->queueMapTask([map, guidLow, mapId, instanceId, target, intoInstance]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || !player->isAlive() || player->isInCombat())
            return;

        if (intoInstance)
            player->setMapEntryPoint(mapId);

        player->safeTeleport(mapId, instanceId, target);
    });
}

void BotMgr::goHome(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;

    if (!worldConfig.bots.publicTransport)
    {
        if (state.homeTimer == 0 && !bot.isInCombat())
        {
            state.homeTimer = 60000;
            queueTeleport(bot, plan.homeMap, 0, plan.home, false);
        }
        return;
    }

    // a teleport was asked for and is on its way
    if (state.homeTimer != 0)
        return;

    // in the queue of the dungeon finder: it stays on the ground, the finder takes it from where
    // it stands and a flight or a ship would be cut off
    if (!bot.isOnTaxi() && bot.GetTransport() == nullptr && state.finderStage != 0)
        return;

    // what attacks it on the road is fought, but not in the air and not on a ship
    if (bot.isInCombat() && !bot.isOnTaxi() && !bot.isInFlight() && bot.GetTransport() == nullptr && grindStep(bot, state, false, false))
        return;

    switch (s_travel.step(bot, state.travel, plan.teamBit, plan.homeMap, plan.home, thinkTime))
    {
        case TravelStep::Arrived:
        {
            setMounted(bot, state, false);
            state.home = bot.GetPosition();
            state.hasHome = true;
            ++m_journeys;
            break;
        }
        case TravelStep::Walk:
        {
            setMounted(bot, state, true);
            travelStep(bot, state, state.travel.walkTarget);
            break;
        }
        case TravelStep::Portal:
        {
            // What the server does for a player that walks into the area of a portal. The packet
            // handler itself reads from the connection of the client, which a bot does not have.
            setMounted(bot, state, false);
            if (const auto* trigger = sMySQLStore.getAreaTrigger(state.travel.triggerId))
                queueTeleport(bot, trigger->mapId, 0, LocationVector(trigger->x, trigger->y, trigger->z, trigger->o), true);
            break;
        }
        case TravelStep::Teleport:
        {
            setMounted(bot, state, false);
            state.homeTimer = 60000;
            queueTeleport(bot, plan.homeMap, 0, plan.home, false);
            break;
        }
        case TravelStep::Stuck:
        {
            // No way and no teleport: a bot that hunts alone takes a hunting ground of the
            // continent it is on, with the level of that ground. Any other bot stays.
            setMounted(bot, state, false);

            std::mt19937 rng(Util::getRandomUInt(0x7FFFFFFF));
            GrindSpot const* ground = plan.role == Role::Solo && onContinent(bot) ? s_world.pickGrind(plan.teamBit, rng, static_cast<int32_t>(bot.GetMapId())) : nullptr;
            if (ground != nullptr)
            {
                state.plan.homeMap = ground->mapId;
                state.plan.home = ground->pos;
                state.plan.level = std::min(ground->level + 2, m_levelCap);
                state.prepared = false;
            }
            else
            {
                state.home = bot.GetPosition();
                state.hasHome = true;
            }
            break;
        }
        default:
        {
            // it waits, flies or is on a ship
            setMounted(bot, state, false);
            break;
        }
    }
}

// The last steps to a dungeon are made on foot: to the door a player walks into. true: it
// stands there, or it gave the way up.
bool BotMgr::walkToDoor(Player& bot, BotState& state, uint32_t thinkTime)
{
    Plan const& plan = state.plan;
    if (!worldConfig.bots.publicTransport || !plan.hasDungeonDoor || bot.GetMapId() != plan.homeMap || state.doorTimer >= 45000)
        return true;

    state.doorTimer += thinkTime;
    return travelStep(bot, state, plan.dungeonDoor);
}

bool BotMgr::travelStep(Player& bot, BotState& state, LocationVector const& target)
{
    const LocationVector own = bot.GetPosition();
    const float distance = distance2d(own, target);
    if (distance < 8.0f)
        return true;

    if (!bot.movespline->Finalized() || state.moveTimer != 0 || bot.isCastingSpell())
        return false;

    state.moveTimer = 400;

    const float step = std::min(distance, 35.0f);
    const float x = own.x + (target.x - own.x) / distance * step;
    const float y = own.y + (target.y - own.y) / distance * step;

    // the ground at the next step, searched from above the head
    const float ground = bot.getMapHeight(LocationVector(x, y, own.z + 12.0f, 0.0f));

    // no ground, a cliff or a wall of rock: this stretch is not walked (as if by flight master)
    if (ground < -5000.0f || std::fabs(ground - own.z) > 30.0f)
    {
        setMounted(bot, state, false);
        bot.teleport(target, bot.getWorldMap());
        return false;
    }

    bot.getMovementManager()->movePoint(MoveIdTravel, x, y, ground, true);
    return false;
}

void BotMgr::setMounted(Player& bot, BotState& state, bool mounted)
{
    if (state.mounted == mounted || (mounted && !worldConfig.bots.mounted))
        return;

    if (mounted)
    {
        if (bot.getLevel() < 20 || bot.isInCombat() || !onContinent(bot))
            return;

        bot.mount(MountDisplay);
        bot.setSpeedRate(TYPE_RUN, bot.getLevel() >= 40 ? 2.0f : 1.6f, true);
    }
    else
    {
        bot.dismount();
        bot.setSpeedRate(TYPE_RUN, bot.getSpeedRate(TYPE_RUN, false), true);
    }

    state.mounted = mounted;
}

void BotMgr::setSitting(Player& bot, BotState& state, bool sitting)
{
    if (state.sitting == sitting)
        return;

    bot.setStandState(sitting ? STANDSTATE_SIT : STANDSTATE_STAND);
    state.sitting = sitting;
}

void BotMgr::chatter(Player& bot, BotState& state)
{
    if (state.chatTimer != 0 || !worldConfig.bots.chatter)
        return;

    state.chatTimer = 180000 + Util::getRandomUInt(600000);

    constexpr uint32_t phraseCount = static_cast<uint32_t>(sizeof(Phrases) / sizeof(Phrases[0]));
    bot.sendChatMessage(CHAT_MSG_SAY, LANG_UNIVERSAL, Phrases[Util::getRandomUInt(phraseCount - 1)]);
    bot.emote(Util::getRandomUInt(1) == 0 ? EMOTE_ONESHOT_TALK : EMOTE_ONESHOT_WAVE);
    ++m_chats;
}

uint32_t BotMgr::usedBackpackSlots(Player& bot) const
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return 0;

    uint32_t used = 0;
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        if (items->GetInventoryItem(slot) != nullptr)
            ++used;
    }

    return used;
}

void BotMgr::sellAndRepair(Player& bot)
{
    ItemInterface* items = bot.getItemInterface();
    if (items == nullptr)
        return;

    // what is better than the equipment is put on first, so that the old pieces are sold
    BotState const* state = worldConfig.bots.upgradeGear && bot.getSession() != nullptr ? bot.getSession()->getBotState() : nullptr;
    if (state != nullptr)
        Bots::upgradeGear(bot, state->combatRole);

    // A better item that could not be put on yet (the bot is in a fight, or the backpack had no
    // room for what it wears) is kept. Only a few, so that the backpack never stays full.
    uint32_t keptUpgrades = 0;

    // everything else in the backpack but the hearthstone goes to the vendor
    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        Item* item = items->GetInventoryItem(slot);
        if (item == nullptr || item->getEntry() == HearthstoneEntry)
            continue;

        // the pick, the knife, the hammer of its profession
        if (bot.getSession() != nullptr && bot.getSession()->getBotState() != nullptr && sBotProfession.isKeptTool(*bot.getSession()->getBotState(), item->getEntry()))
            continue;

        // what a quest of the bot asks for or gave it
        if (sBotQuest.keepsItem(bot, item->getEntry()))
            continue;

        if (state != nullptr && keptUpgrades < MaxKeptUpgrades && item->getItemProperties() != nullptr
            && Bots::isGearUpgrade(bot, state->combatRole, *item->getItemProperties()))
        {
            ++keptUpgrades;
            continue;
        }

        const uint32_t price = item->getSellPrice(item->getStackCount());
        if (price != 0)
            bot.modCoinage(price);

        items->SafeFullRemoveItemFromSlot(INVENTORY_SLOT_NOT_SET, slot);
    }

    for (int16_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        if (Item* item = items->GetInventoryItem(slot))
            item->repairItem(&bot);
    }
}

void BotMgr::rebuildSpells(Player& bot, BotState& state) const
{
    state.spellLevel = bot.getLevel();
    state.attackSpells.clear();
    state.healSpells.clear();
    state.spellCursor = 0;

    for (const uint32_t spellId : bot.getSpellSet())
    {
        SpellInfo const* spell = sSpellMgr.getSpellInfo(spellId);
        if (spell == nullptr || spell->isPassive() || spell->isProfession())
            continue;

        // the attack and shoot "spells" belong to the swing timer and need the right weapon
        if (spell->hasEffect(SPELL_EFFECT_ATTACK) || spell->isRangedAutoRepeat())
            continue;

        if (spell->isHealingSpell())
            state.healSpells.push_back(spell);
        else if (spell->isDamagingSpell())
            state.attackSpells.push_back(spell);
    }

    // the same order on every run, the highest (newest) spells first
    const auto byId = [](SpellInfo const* left, SpellInfo const* right) { return left->getId() > right->getId(); };
    std::sort(state.attackSpells.begin(), state.attackSpells.end(), byId);
    std::sort(state.healSpells.begin(), state.healSpells.end(), byId);

    // a character of level 80 knows every rank of every spell: the best dozen is what it uses
    if (state.attackSpells.size() > 12)
        state.attackSpells.resize(12);
    if (state.healSpells.size() > 4)
        state.healSpells.resize(4);

    // class play: the same spells by what they do
    if (isClassPlay())
        Bots::buildSpellBook(bot, state.book);
}

Unit* BotMgr::findTarget(Player& bot, bool onlyAttackers, bool elitesToo) const
{
    thread_local std::vector<Creature*> s_creatures;
    s_creatures.clear();
    bot.getWorldMap()->getSpatialIndex().collectObjectsInRange<Creature>(bot.GetPosition(), worldConfig.bots.searchRange, s_creatures);

    struct Candidate
    {
        Creature* creature;
        float score;
    };
    thread_local std::vector<Candidate> s_candidates;
    s_candidates.clear();

    const uint64_t ownGuid = bot.getGuid();
    const uint32_t ownLevel = bot.getLevel();
    bool attacked = false;

    // what the quests of the bot ask for, see BotQuest.hpp
    QuestState const* quests = Bots::questTargetsOf(bot);

    for (Creature* creature : s_creatures)
    {
        if (creature == nullptr || !creature->IsInWorld() || !creature->isAlive() || creature->isPet())
            continue;

        const bool attacksBot = creature->getTargetGuid() == ownGuid && creature->isInCombat();
        const bool forQuest = quests != nullptr && Bots::isQuestTarget(*quests, creature->getEntry());

        if (!attacksBot)
        {
            if (onlyAttackers)
                continue;

            CreatureProperties const* properties = creature->GetCreatureProperties();
            if (properties == nullptr || properties->Type == UNIT_TYPE_CRITTER || properties->NPCFLags != 0)
                continue;

            if (!elitesToo && properties->Rank != 0)
                continue;

            // alone a player hunts what is at or below its own level, for a quest a little above it
            if (creature->getLevel() > ownLevel + (forQuest ? 2u : 0u))
                continue;

            // somebody else fights it
            if (creature->isTagged() && !creature->isTaggedByPlayerOrItsGroup(&bot))
                continue;

            if (std::fabs(creature->GetPositionZ() - bot.GetPositionZ()) > 12.0f)
                continue;
        }

        if (!bot.isValidAttackableTarget(creature))
            continue;

        float score = bot.CalcDistance(creature);
        if (attacksBot)
        {
            score -= 1000.0f;
            attacked = true;
        }
        else if (forQuest)
        {
            // a creature of a quest comes before one that only stands nearer
            score *= 0.2f;
        }

        s_candidates.push_back({ creature, score });
    }

    // a creature that stands with others brings them along: the ones that stand alone first
    for (Candidate& candidate : s_candidates)
    {
        if (candidate.score < 0.0f)
            continue;

        uint32_t company = 0;
        for (const Candidate& other : s_candidates)
        {
            if (other.creature != candidate.creature && other.score >= 0.0f && candidate.creature->CalcDistance(other.creature) < 12.0f)
                ++company;
        }

        candidate.score += 15.0f * static_cast<float>(company);
    }

    // hurt and left alone: eat first
    if (!attacked && bot.getHealthPct() < 60)
        return nullptr;

    std::sort(s_candidates.begin(), s_candidates.end(), [](Candidate const& left, Candidate const& right) { return left.score < right.score; });

    uint32_t checked = 0;
    for (const Candidate& candidate : s_candidates)
    {
        if (candidate.score < 0.0f || bot.IsWithinLOSInMap(candidate.creature))
            return candidate.creature;

        if (++checked >= 3)
            break;
    }

    return nullptr;
}

void BotMgr::moveNear(Player& bot, BotState& state, Unit const& target, float distance)
{
    if (state.moveTimer != 0)
        return;

    state.moveTimer = 1000;

    const LocationVector own = bot.GetPosition();
    const LocationVector there = target.GetPosition();

    float dirX = own.x - there.x;
    float dirY = own.y - there.y;
    const float length = std::sqrt(dirX * dirX + dirY * dirY);
    if (length < 0.1f)
        return;

    dirX /= length;
    dirY /= length;

    const float stopAt = std::min(distance, length);
    bot.getMovementManager()->movePoint(MoveIdChase, there.x + dirX * stopAt, there.y + dirY * stopAt, there.z, true);
}

void BotMgr::fight(Player& bot, BotState& state, Unit& victim)
{
    if (bot.getTargetGuid() != victim.getGuid())
        bot.setTargetGuid(victim.getGuid());

    const bool moving = !bot.movespline->Finalized();
    const bool casting = bot.isCastingSpell();
    const float distance = bot.CalcDistance(&victim);

    // the spell and swing checks of the server use the orientation of the bot
    if (!casting && !bot.isInFront(&victim))
    {
        const float angle = bot.getAbsoluteAngle(&victim);
        if (moving)
            bot.SetOrientation(angle);
        else
            bot.setFacing(angle);
    }

    if (!bot.isAttacking())
    {
        bot.smsg_AttackStart(&victim);
        bot.eventAttackStart();
    }

    bool castSomething = false;
    if (!casting && !state.attackSpells.empty())
    {
        const uint32_t spellCount = static_cast<uint32_t>(state.attackSpells.size());
        for (uint32_t attempt = 0; attempt < std::min<uint32_t>(spellCount, 3); ++attempt)
        {
            SpellInfo const* spell = state.attackSpells[state.spellCursor % spellCount];
            ++state.spellCursor;

            const float range = spell->getMaxRange(false, &bot);
            if (range > 0.0f && distance > range + 3.0f)
                continue;

            const SpellCastResult result = bot.castSpell(&victim, spell, false);
            if (result == SPELL_CAST_SUCCESS)
            {
                ++m_casts;
                castSomething = true;
                break;
            }

            // stand still for the next try
            if (result == SPELL_FAILED_MOVING)
            {
                bot.stopMoving();
                break;
            }
        }
    }

    if (castSomething || casting)
        return;

    // a caster keeps its distance while it has power for spells, everybody else goes in
    const bool fromRange = fightsFromRange(bot) && !state.attackSpells.empty() && bot.getPowerPct(bot.getPowerType()) >= 15;
    if (fromRange)
    {
        if (distance > worldConfig.bots.casterRange + 5.0f || !bot.IsWithinLOSInMap(&victim))
            moveNear(bot, state, victim, worldConfig.bots.casterRange - 5.0f);
    }
    else if (!bot.canReachWithAttack(&victim))
    {
        moveNear(bot, state, victim, 1.5f);
    }
}

void BotMgr::fightClassPlay(Player& bot, BotState& state, Unit& victim)
{
    if (bot.getTargetGuid() != victim.getGuid())
        bot.setTargetGuid(victim.getGuid());

    const CombatRole role = state.combatRole;
    const bool moving = !bot.movespline->Finalized();
    const bool casting = bot.isCastingSpell();

    // The tank goes in first: everybody else leaves a creature that does not fight yet to it
    // for a few seconds.
    if (role != CombatRole::Tank && state.tankGuid != 0 && victim.isCreature() && !victim.isInCombat())
    {
        const uint32_t now = Util::getMSTime();
        if (state.holdGuid != victim.getGuid())
        {
            state.holdGuid = victim.getGuid();
            state.holdUntil = now + 5000;
        }

        if (static_cast<int32_t>(state.holdUntil - now) > 0)
        {
            Player* tank = bot.getWorldMapPlayer(state.tankGuid);
            if (tank != nullptr && tank->IsInWorld() && tank->isAlive() && bot.CalcDistance(tank) < worldConfig.bots.leashRange)
                return;
        }
    }

    // the spell and swing checks of the server use the orientation of the bot (a heal needs
    // none, the healer looks at the victim for the damage it does when nobody is hurt)
    if (!casting && !bot.isInFront(&victim))
    {
        const float angle = bot.getAbsoluteAngle(&victim);
        if (moving)
            bot.SetOrientation(angle);
        else
            bot.setFacing(angle);
    }

    if (!bot.isAttacking())
    {
        bot.smsg_AttackStart(&victim);
        bot.eventAttackStart();
    }

    if (casting)
        return;

    if (Bots::castInFight(bot, state, victim))
    {
        ++m_casts;
        return;
    }

    // it stopped to cast, or a cast started that the core did not report as one
    if (bot.isCastingSpell())
        return;

    const float distance = bot.CalcDistance(&victim);

    // A healer stays back whatever happens, a tank goes in. Everybody else as before: a caster
    // keeps its distance while it has power for spells.
    bool fromRange = false;
    if (role == CombatRole::Healer)
        fromRange = true;
    else if (role != CombatRole::Tank)
        fromRange = fightsFromRange(bot) && Bots::hasRangedAttack(state.book) && bot.getPowerPct(bot.getPowerType()) >= 15;

    if (fromRange)
    {
        if (distance > worldConfig.bots.casterRange + 5.0f || !bot.IsWithinLOSInMap(&victim))
            moveNear(bot, state, victim, worldConfig.bots.casterRange - 5.0f);
    }
    else if (!bot.canReachWithAttack(&victim))
    {
        moveNear(bot, state, victim, 1.5f);
    }
}

void BotMgr::updateCombatRole(Player& bot, BotState& state)
{
    // a group of the dungeon finder: the finder gave the roles
    if (Bots::BotDungeonFinder::isInside(state))
    {
        sBotDungeonFinder.applyRoles(bot, state);
        return;
    }

    state.partyGuids.clear();
    state.tankGuid = 0;
    state.combatRole = CombatRole::Damage;

    Group* group = bot.getGroup();
    if (group == nullptr || state.plan.partyKey == 0)
        return;

    // The members of the party that are logged in and in the group, like formParty() reads
    // them: they can be on any map. The lowest guid that can do it gets the role, so every
    // member comes to the same result on its own.
    struct Member
    {
        uint32_t guidLow;
        uint8_t playerClass;
    };
    thread_local std::vector<Member> s_members;
    s_members.clear();

    const Party party = partyOf(state.plan.partyKey);
    for (const uint32_t memberGuid : party.members)
    {
        if (memberGuid == bot.getGuidLow())
        {
            s_members.push_back({ memberGuid, bot.getClass() });
            continue;
        }

        Player* member = sObjectMgr.getPlayer(memberGuid);
        if (member == nullptr || !member->IsInWorld() || member->getGroup() != group)
            continue;

        s_members.push_back({ memberGuid, member->getClass() });
        state.partyGuids.push_back(member->getGuid());

        if (s_members.size() >= 40)
            break;
    }

    if (s_members.size() < 2)
        return;

    std::sort(s_members.begin(), s_members.end(), [](Member const& left, Member const& right) { return left.guidLow < right.guidLow; });

    // one tank
    uint32_t tankGuid = 0;
    for (const Member& member : s_members)
    {
        if (Bots::canTank(member.playerClass))
        {
            tankGuid = member.guidLow;
            break;
        }
    }

    if (tankGuid == bot.getGuidLow())
    {
        state.combatRole = CombatRole::Tank;
        return;
    }

    if (tankGuid != 0)
    {
        if (Player* tank = sObjectMgr.getPlayer(tankGuid))
            state.tankGuid = tank->getGuid();
    }

    // one healer for every five members
    uint32_t healers = (static_cast<uint32_t>(s_members.size()) + 4) / 5;
    for (const Member& member : s_members)
    {
        if (healers == 0)
            break;

        if (member.guidLow == tankGuid || !Bots::canHeal(member.playerClass))
            continue;

        if (member.guidLow == bot.getGuidLow())
        {
            state.combatRole = CombatRole::Healer;
            return;
        }

        --healers;
    }
}

bool BotMgr::tryLoot(Player& bot, BotState& state)
{
    Creature* corpse = bot.getWorldMapCreature(state.lootGuid);
    if (corpse == nullptr || corpse->isAlive() || state.lootTimer == 0 || !corpse->HasLootForPlayer(&bot))
    {
        state.lootGuid = 0;
        return false;
    }

    if (bot.CalcDistance(corpse) > 4.5f)
    {
        moveNear(bot, state, *corpse, 1.5f);
        return true;
    }

    WorldSession* session = bot.getSession();
    const uint64_t corpseGuid = corpse->getGuid();

    // what a client does with its loot window: open, take the money, take every item, close
    bot.sendLoot(corpseGuid, LOOT_CORPSE, bot.GetMapId());

    Loot& loot = corpse->loot;
    if (loot.gold != 0)
    {
        m_lootedCopper += loot.gold;

        WorldPacket noData;
        session->handleLootMoneyOpcode(noData);
    }

    // The party rolls for what is good enough (the loot window has just started the rolls):
    // the bot gives its answer, as the roll window of a client does. Need for what makes it
    // stronger, greed for the rest. The item goes to the winner when all have answered or
    // the time of the roll is over.
    if (bot.getGroup() != nullptr)
    {
        const bool needOnUpgrades = worldConfig.bots.upgradeGear && worldConfig.bots.needOnUpgrades;
        for (LootItem& lootItem : loot.items)
        {
            if (lootItem.roll == nullptr || lootItem.itemproto == nullptr)
                continue;

            // who cannot carry the item is not asked
            if (bot.getItemInterface()->CanReceiveItem(lootItem.itemproto, lootItem.count) != 0)
                continue;

            lootItem.playerRolled(&bot, Bots::lootRollChoice(bot, state.combatRole, *lootItem.itemproto, needOnUpgrades));
        }
    }

    bool lootedEquipment = false;
    const uint8_t slots = loot.getMaxSlotInLootFor(&bot);
    for (uint8_t slot = 0; slot < slots; ++slot)
    {
        if (Item const* looted = bot.storeNewLootItem(slot, &loot))
        {
            ++m_lootedItems;
            if (looted->getItemProperties() != nullptr && looted->getItemProperties()->InventoryType != INVTYPE_NON_EQUIP)
                lootedEquipment = true;
        }
    }

    // something to wear: the next think looks whether it is better than what the bot has
    if (lootedEquipment)
        state.gearTimer = 0;

    session->doLootRelease(WoWGuid(corpseGuid));

    state.lootGuid = 0;
    return true;
}

void BotMgr::releaseLoot(Player& bot, uint64_t lootGuid) const
{
    if (WorldSession* session = bot.getSession())
        session->doLootRelease(WoWGuid(lootGuid));
}

void BotMgr::wander(Player& bot, BotState& state)
{
    if (state.wanderTimer != 0 || !bot.movespline->Finalized() || bot.isCastingSpell())
        return;

    state.wanderTimer = 3000 + Util::getRandomUInt(6000);

    const LocationVector own = bot.GetPosition();

    float angle = Util::getRandomFloat(6.2831853f);
    float distance = 6.0f + Util::getRandomFloat(12.0f);

    // too far from where it started: back in that direction
    const float homeX = state.home.x - own.x;
    const float homeY = state.home.y - own.y;
    if (homeX * homeX + homeY * homeY > HomeRange * HomeRange)
        angle = std::atan2(homeY, homeX);

    LocationVector destination(own.x + std::cos(angle) * distance, own.y + std::sin(angle) * distance, own.z + 3.0f, angle);

    const float ground = bot.getMapHeight(destination);
    // no ground there, or a cliff
    if (ground < -5000.0f || std::fabs(ground - own.z) > 6.0f)
        return;

    bot.getMovementManager()->movePoint(MoveIdWander, destination.x, destination.y, ground, true);
    ++m_walks;
}
