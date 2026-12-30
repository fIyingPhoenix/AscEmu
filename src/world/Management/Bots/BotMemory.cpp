/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotMemory.hpp"

#include "Database/Database.hpp"
#include "Database/Field.hpp"
#include "Logging/Log.hpp"
#include "Logging/Logger.hpp"
#include "Server/DatabaseDefinition.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"

#include <cmath>
#include <limits>
#include <memory>

using namespace Bots;

namespace
{
    // most rows of a table, see MemoryTable::evict()
    constexpr size_t DungeonCap = 1024;
    constexpr size_t PlaceCap = 32768;
    constexpr size_t GroundCap = 16384;
    constexpr size_t CreatureCap = 32768;
    constexpr size_t PriceCap = 32768;
    constexpr size_t QuestCap = 16384;

    // rows in one statement of a save: a statement stays far below the packet limit of the database
    constexpr uint32_t RowsPerStatement = 200;

    // the bonus of what is known nothing of, see scoreOf()
    constexpr float OptimismBonus = 0.25f;
    constexpr float MiddleScore = 0.5f;

    // outcomes before a dungeon or a quest can be called bad, and the average below which it is
    constexpr uint32_t BadSamples = 5;
    constexpr float BadScore = 0.3f;

    // a wipe takes this much off what a visit to a dungeon counts, up to five of them
    constexpr float WipeCost = 0.1f;

    // a place in a dungeon
    constexpr float PlaceCell = 32.0f;          // yards
    constexpr uint32_t DeadlyWipes = 3;
    constexpr float DeadlyRisk = 0.5f;
    constexpr uint32_t HopelessWipes = 6;
    constexpr float HopelessRisk = 0.75f;

    // a hunting ground
    constexpr float GroundCell = 256.0f;        // yards
    constexpr uint32_t LevelsPerBand = 5;
    constexpr uint32_t GroundWindow = 10;       // minutes of hunting that make one outcome
    constexpr float HalfKillsPerHour = 40.0f;   // this many give half of the share of the kills
    constexpr float DeathsPerKillScale = 10.0f; // one death in this many kills gives half of the share of the deaths

    // a creature
    constexpr uint32_t DangerFights = 5;        // fights before a creature can be called dangerous
    constexpr float DangerFactor = 2.0f;
    constexpr float DangerMargin = 0.15f;
    constexpr float BandRate = 0.01f;           // what one fight counts in the average of its level band

    // an auction
    constexpr double SoldStep = 1.05;
    constexpr double ExpiredStep = 0.85;

    // averages are saved as whole numbers: no decimal point that a locale could write differently
    constexpr double ScoreScale = 10000.0;      // numbers from 0 to 1
    constexpr double ValueScale = 1000.0;       // sizes, seconds, minutes, kills per hour

    constexpr const char* DungeonTable = "bot_memory_dungeon";
    constexpr const char* DungeonKeys = "`map`,`difficulty`";
    constexpr const char* DungeonColumns = "`visits`,`finished`,`bosses_left`,`given_up`,`wipes`,`minutes`,`score`,`updated`";

    constexpr const char* PlaceTable = "bot_memory_place";
    constexpr const char* PlaceKeys = "`map`,`place`";
    constexpr const char* PlaceColumns = "`pulls`,`wipes`,`kills`,`boss_tries`,`boss_kills`,`pack_size`,`risk`,`updated`";

    constexpr const char* GroundTable = "bot_memory_ground";
    constexpr const char* GroundKeys = "`ground`,`level_band`";
    constexpr const char* GroundColumns = "`kills`,`deaths`,`minutes`,`samples`,`kills_per_hour`,`deaths_per_kill`,`updated`";

    constexpr const char* CreatureTable = "bot_memory_creature";
    constexpr const char* CreatureKeys = "`entry`";
    constexpr const char* CreatureColumns = "`level_band`,`fights`,`deaths`,`fight_seconds`,`danger`,`updated`";

    constexpr const char* PriceTable = "bot_memory_price";
    constexpr const char* PriceKeys = "`item`";
    constexpr const char* PriceColumns = "`sold`,`expired`,`price`,`last_posted`,`updated`";

    constexpr const char* QuestTable = "bot_memory_quest";
    constexpr const char* QuestKeys = "`quest`";
    constexpr const char* QuestColumns = "`accepted`,`completed`,`abandoned`,`minutes`,`score`,`updated`";

    constexpr const char* TableNames[] = { DungeonTable, PlaceTable, GroundTable, CreatureTable, PriceTable, QuestTable };

    // made at the start when they are missing: the memory needs no step by hand
    constexpr const char* TableDefinitions[] =
    {
        "CREATE TABLE IF NOT EXISTS `bot_memory_dungeon` ("
        "`map` int unsigned NOT NULL,"
        "`difficulty` tinyint unsigned NOT NULL DEFAULT 0,"
        "`visits` int unsigned NOT NULL DEFAULT 0,"
        "`finished` int unsigned NOT NULL DEFAULT 0,"
        "`bosses_left` int unsigned NOT NULL DEFAULT 0 COMMENT 'left with a boss dead and others alive',"
        "`given_up` int unsigned NOT NULL DEFAULT 0,"
        "`wipes` int unsigned NOT NULL DEFAULT 0,"
        "`minutes` int unsigned NOT NULL DEFAULT 0,"
        "`score` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 10000',"
        "`updated` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time',"
        "PRIMARY KEY (`map`,`difficulty`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='Bot System'",

        "CREATE TABLE IF NOT EXISTS `bot_memory_place` ("
        "`map` int unsigned NOT NULL,"
        "`place` int unsigned NOT NULL COMMENT 'square of 32 yards',"
        "`pulls` int unsigned NOT NULL DEFAULT 0,"
        "`wipes` int unsigned NOT NULL DEFAULT 0,"
        "`kills` int unsigned NOT NULL DEFAULT 0 COMMENT 'fights won',"
        "`boss_tries` int unsigned NOT NULL DEFAULT 0,"
        "`boss_kills` int unsigned NOT NULL DEFAULT 0,"
        "`pack_size` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 1000',"
        "`risk` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 10000',"
        "`updated` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time',"
        "PRIMARY KEY (`map`,`place`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='Bot System'",

        "CREATE TABLE IF NOT EXISTS `bot_memory_ground` ("
        "`ground` int unsigned NOT NULL COMMENT 'map and square of 256 yards',"
        "`level_band` tinyint unsigned NOT NULL DEFAULT 0 COMMENT 'level / 5',"
        "`kills` int unsigned NOT NULL DEFAULT 0,"
        "`deaths` int unsigned NOT NULL DEFAULT 0,"
        "`minutes` int unsigned NOT NULL DEFAULT 0,"
        "`samples` int unsigned NOT NULL DEFAULT 0 COMMENT 'outcomes of ten minutes',"
        "`kills_per_hour` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 1000',"
        "`deaths_per_kill` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 10000',"
        "`updated` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time',"
        "PRIMARY KEY (`ground`,`level_band`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='Bot System'",

        "CREATE TABLE IF NOT EXISTS `bot_memory_creature` ("
        "`entry` int unsigned NOT NULL,"
        "`level_band` tinyint unsigned NOT NULL DEFAULT 0 COMMENT 'of the bot that fought it last, level / 5',"
        "`fights` int unsigned NOT NULL DEFAULT 0,"
        "`deaths` int unsigned NOT NULL DEFAULT 0 COMMENT 'of the bot',"
        "`fight_seconds` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 1000',"
        "`danger` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 10000',"
        "`updated` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time',"
        "PRIMARY KEY (`entry`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='Bot System'",

        "CREATE TABLE IF NOT EXISTS `bot_memory_price` ("
        "`item` int unsigned NOT NULL,"
        "`sold` int unsigned NOT NULL DEFAULT 0,"
        "`expired` int unsigned NOT NULL DEFAULT 0,"
        "`price` int unsigned NOT NULL DEFAULT 0 COMMENT 'learned buyout of one piece, copper',"
        "`last_posted` int unsigned NOT NULL DEFAULT 0 COMMENT 'buyout of one piece, copper',"
        "`updated` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time',"
        "PRIMARY KEY (`item`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='Bot System'",

        "CREATE TABLE IF NOT EXISTS `bot_memory_quest` ("
        "`quest` int unsigned NOT NULL,"
        "`accepted` int unsigned NOT NULL DEFAULT 0,"
        "`completed` int unsigned NOT NULL DEFAULT 0,"
        "`abandoned` int unsigned NOT NULL DEFAULT 0,"
        "`minutes` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 1000',"
        "`score` int unsigned NOT NULL DEFAULT 0 COMMENT 'moving average x 10000',"
        "`updated` int unsigned NOT NULL DEFAULT 0 COMMENT 'unix time',"
        "PRIMARY KEY (`quest`)"
        ") ENGINE=InnoDB DEFAULT CHARSET=utf8mb4 COLLATE=utf8mb4_unicode_ci COMMENT='Bot System'"
    };

    uint32_t timeNow()
    {
        return static_cast<uint32_t>(Util::getTimeNow());
    }

    uint32_t toFixed(float value, double scale)
    {
        const double scaled = std::clamp(static_cast<double>(value) * scale, 0.0, 4000000000.0);
        return static_cast<uint32_t>(std::llround(scaled));
    }

    float fromFixed(uint32_t value, double scale)
    {
        return static_cast<float>(static_cast<double>(value) / scale);
    }

    uint32_t toCopper(double price)
    {
        const double highest = static_cast<double>(std::numeric_limits<int32_t>::max());
        return static_cast<uint32_t>(std::llround(std::clamp(price, 1.0, highest)));
    }

    uint64_t dungeonRowKey(uint32_t mapId, uint8_t difficulty)
    {
        return (static_cast<uint64_t>(mapId) << 8) | difficulty;
    }

    uint64_t placeRowKey(uint32_t mapId, uint32_t place)
    {
        return (static_cast<uint64_t>(mapId) << 32) | place;
    }

    uint64_t groundRowKey(uint32_t groundKey, uint8_t levelBand)
    {
        return (static_cast<uint64_t>(groundKey) << 8) | levelBand;
    }

    /// whole numbers with commas between them, as the values of a statement
    template <typename... Values>
    void appendValues(std::string& sql, Values... values)
    {
        bool isFirst = true;
        const auto append = [&sql, &isFirst](uint64_t value)
        {
            if (!isFirst)
                sql += ',';

            isFirst = false;
            sql += std::to_string(value);
        };

        (append(static_cast<uint64_t>(values)), ...);
    }

    /// Reads a table, the rows that changed last first and not more than it may hold.
    /// `read` gets the fields of a row: the keys, then the columns.
    template <typename Read>
    void loadTable(const char* name, const char* keys, const char* columns, size_t cap, Read&& read)
    {
        std::string sql = "SELECT ";
        sql += keys;
        sql += ',';
        sql += columns;
        sql += " FROM `";
        sql += name;
        sql += "` ORDER BY `updated` DESC LIMIT ";
        sql += std::to_string(cap);

        if (auto result = CharacterDatabase.queryNA(sql.c_str()))
        {
            do
            {
                const Field* fields = result->fetch();
                read(fields);
            } while (result->nextRow());
        }
    }

    /// Puts the statements for a table into the batch: the rows that left the memory are
    /// deleted, the rows that changed are written. Returns how many were written; `work`
    /// counts both.
    template <typename Row, typename WriteKey, typename WriteRow>
    uint64_t saveTable(MemoryTable<Row>& table, size_t cap, const char* name, const char* keys, const char* columns, QueryBuffer& buffer,
        uint64_t& work, WriteKey&& writeKey, WriteRow&& writeRow)
    {
        std::vector<uint64_t> removed;
        table.evict(cap, removed);

        std::string sql;
        for (size_t i = 0; i < removed.size(); ++i)
        {
            if (i % RowsPerStatement == 0)
            {
                if (!sql.empty())
                {
                    sql += ')';
                    buffer.addQueryStr(sql);
                }

                sql = "DELETE FROM `";
                sql += name;
                sql += "` WHERE (";
                sql += keys;
                sql += ") IN (";
            }
            else
            {
                sql += ',';
            }

            sql += '(';
            writeKey(sql, removed[i]);
            sql += ')';
        }

        if (!sql.empty())
        {
            sql += ')';
            buffer.addQueryStr(sql);
        }

        work += removed.size();

        uint64_t rows = 0;
        uint32_t inStatement = 0;
        sql.clear();

        table.takeDirty([&](uint64_t key, Row const& row)
        {
            if (inStatement == 0)
            {
                sql = "REPLACE INTO `";
                sql += name;
                sql += "` (";
                sql += keys;
                sql += ',';
                sql += columns;
                sql += ") VALUES ";
            }
            else
            {
                sql += ',';
            }

            sql += '(';
            writeKey(sql, key);
            sql += ',';
            writeRow(sql, row);
            sql += ')';

            ++rows;
            ++inStatement;
            if (inStatement == RowsPerStatement)
            {
                buffer.addQueryStr(sql);
                inStatement = 0;
            }
        });

        if (inStatement != 0)
            buffer.addQueryStr(sql);

        work += rows;
        return rows;
    }
}

BotMemory& BotMemory::getInstance()
{
    static BotMemory mInstance;
    return mInstance;
}

//////////////////////////////////////////////////////////////////////////////////////////
// World thread: start, save, end

void BotMemory::start(MemorySettings const& settings)
{
    if (m_started)
        return;

    m_started = true;
    m_learnRate.store(static_cast<float>(std::clamp<uint32_t>(settings.learnRate, 1, 50)) / 100.0f, std::memory_order_relaxed);
    m_explorePercent.store(std::min<uint32_t>(settings.explorePercent, 50), std::memory_order_relaxed);
    m_saveInterval = std::clamp<uint32_t>(settings.saveMinutes, 1, 60) * 60000;

    if (!settings.enabled)
        return;

    if (!createTables())
    {
        sLogger.failure("TestBots : memory: a table of it could not be made in the character database, the bots learn nothing in this run");
        return;
    }

    if (settings.reset)
        forget();
    else
        load();

    m_active.store(true, std::memory_order_relaxed);

    sLogger.info("TestBots : memory: read {} dungeons, {} places, {} grounds, {} creatures, {} prices, {} quests (learn rate {} percent, exploring {} percent)",
        m_dungeons.size(), m_places.size(), m_grounds.size(), m_creatures.size(), m_prices.size(), m_quests.size(),
        std::clamp<uint32_t>(settings.learnRate, 1, 50), m_explorePercent.load(std::memory_order_relaxed));
}

bool BotMemory::createTables() const
{
    for (const char* definition : TableDefinitions)
    {
        if (!CharacterDatabase.waitExecuteNA(definition))
            return false;
    }

    return true;
}

void BotMemory::forget()
{
    for (const char* name : TableNames)
    {
        std::string sql = "DELETE FROM `";
        sql += name;
        sql += '`';
        CharacterDatabase.waitExecuteNA(sql.c_str());
    }

    m_dungeons.clear();
    m_places.clear();
    m_grounds.clear();
    m_creatures.clear();
    m_prices.clear();
    m_quests.clear();
}

void BotMemory::load()
{
    uint64_t visits = 0;
    loadTable(DungeonTable, DungeonKeys, DungeonColumns, DungeonCap, [this, &visits](const Field* fields)
    {
        DungeonRow row;
        row.visits = fields[2].asUint32();
        row.finished = fields[3].asUint32();
        row.bossesLeft = fields[4].asUint32();
        row.givenUp = fields[5].asUint32();
        row.wipes = fields[6].asUint32();
        row.minutes = fields[7].asUint32();
        row.score = fromFixed(fields[8].asUint32(), ScoreScale);
        row.updated = fields[9].asUint32();
        visits += row.visits;
        m_dungeons.load(dungeonRowKey(fields[0].asUint32(), fields[1].asUint8()), row);
    });
    m_dungeonVisits.store(visits, std::memory_order_relaxed);

    loadTable(PlaceTable, PlaceKeys, PlaceColumns, PlaceCap, [this](const Field* fields)
    {
        PlaceRow row;
        row.pulls = fields[2].asUint32();
        row.wipes = fields[3].asUint32();
        row.kills = fields[4].asUint32();
        row.bossTries = fields[5].asUint32();
        row.bossKills = fields[6].asUint32();
        row.packSize = fromFixed(fields[7].asUint32(), ValueScale);
        row.risk = fromFixed(fields[8].asUint32(), ScoreScale);
        row.updated = fields[9].asUint32();
        m_places.load(placeRowKey(fields[0].asUint32(), fields[1].asUint32()), row);
    });

    loadTable(GroundTable, GroundKeys, GroundColumns, GroundCap, [this](const Field* fields)
    {
        GroundRow row;
        row.kills = fields[2].asUint32();
        row.deaths = fields[3].asUint32();
        row.minutes = fields[4].asUint32();
        row.samples = fields[5].asUint32();
        row.killsPerHour = fromFixed(fields[6].asUint32(), ValueScale);
        row.deathsPerKill = fromFixed(fields[7].asUint32(), ScoreScale);
        row.updated = fields[8].asUint32();
        m_grounds.load(groundRowKey(fields[0].asUint32(), fields[1].asUint8()), row);
    });

    // the average of a level band is not saved: it is the one of its creatures
    std::array<double, BandCount> bandDeaths{};
    std::array<uint64_t, BandCount> bandFights{};

    loadTable(CreatureTable, CreatureKeys, CreatureColumns, CreatureCap, [this, &bandDeaths, &bandFights](const Field* fields)
    {
        CreatureRow row;
        row.band = static_cast<uint8_t>(std::min<uint32_t>(fields[1].asUint8(), BandCount - 1));
        row.fights = fields[2].asUint32();
        row.deaths = fields[3].asUint32();
        row.seconds = fromFixed(fields[4].asUint32(), ValueScale);
        row.danger = fromFixed(fields[5].asUint32(), ScoreScale);
        row.updated = fields[6].asUint32();
        bandDeaths[row.band] += static_cast<double>(row.danger) * row.fights;
        bandFights[row.band] += row.fights;
        m_creatures.load(fields[0].asUint32(), row);
    });

    for (size_t band = 0; band < BandCount; ++band)
    {
        if (bandFights[band] == 0)
            continue;

        m_bandDanger[band].store(static_cast<float>(bandDeaths[band] / static_cast<double>(bandFights[band])), std::memory_order_relaxed);
        m_bandFights[band].store(static_cast<uint32_t>(std::min<uint64_t>(bandFights[band], 1000000)), std::memory_order_relaxed);
    }

    loadTable(PriceTable, PriceKeys, PriceColumns, PriceCap, [this](const Field* fields)
    {
        PriceRow row;
        row.sold = fields[1].asUint32();
        row.expired = fields[2].asUint32();
        row.price = fields[3].asUint32();
        row.lastPosted = fields[4].asUint32();
        row.updated = fields[5].asUint32();
        m_prices.load(fields[0].asUint32(), row);
    });

    loadTable(QuestTable, QuestKeys, QuestColumns, QuestCap, [this](const Field* fields)
    {
        QuestRow row;
        row.accepted = fields[1].asUint32();
        row.completed = fields[2].asUint32();
        row.abandoned = fields[3].asUint32();
        row.minutes = fromFixed(fields[4].asUint32(), ValueScale);
        row.score = fromFixed(fields[5].asUint32(), ScoreScale);
        row.updated = fields[6].asUint32();
        m_quests.load(fields[0].asUint32(), row);
    });
}

void BotMemory::update(uint32_t diff)
{
    if (!isEnabled())
        return;

    m_saveTimer += diff;
    if (m_saveTimer < m_saveInterval)
        return;

    m_saveTimer = 0;
    save();
}

void BotMemory::shutdown()
{
    // (nothing is noted from here on, so the save below is the last word)
    if (!m_active.exchange(false))
        return;

    save();
}

void BotMemory::save()
{
    std::lock_guard<std::mutex> guard(m_saveMutex);

    auto buffer = std::make_unique<QueryBuffer>();
    uint64_t work = 0;
    uint64_t rows = 0;

    rows += saveTable(m_dungeons, DungeonCap, DungeonTable, DungeonKeys, DungeonColumns, *buffer, work,
        [](std::string& sql, uint64_t key) { appendValues(sql, key >> 8, key & 0xFF); },
        [](std::string& sql, DungeonRow const& row)
        {
            appendValues(sql, row.visits, row.finished, row.bossesLeft, row.givenUp, row.wipes, row.minutes, toFixed(row.score, ScoreScale), row.updated);
        });

    rows += saveTable(m_places, PlaceCap, PlaceTable, PlaceKeys, PlaceColumns, *buffer, work,
        [](std::string& sql, uint64_t key) { appendValues(sql, key >> 32, key & 0xFFFFFFFFull); },
        [](std::string& sql, PlaceRow const& row)
        {
            appendValues(sql, row.pulls, row.wipes, row.kills, row.bossTries, row.bossKills, toFixed(row.packSize, ValueScale), toFixed(row.risk, ScoreScale), row.updated);
        });

    rows += saveTable(m_grounds, GroundCap, GroundTable, GroundKeys, GroundColumns, *buffer, work,
        [](std::string& sql, uint64_t key) { appendValues(sql, key >> 8, key & 0xFF); },
        [](std::string& sql, GroundRow const& row)
        {
            appendValues(sql, row.kills, row.deaths, row.minutes, row.samples, toFixed(row.killsPerHour, ValueScale), toFixed(row.deathsPerKill, ScoreScale), row.updated);
        });

    rows += saveTable(m_creatures, CreatureCap, CreatureTable, CreatureKeys, CreatureColumns, *buffer, work,
        [](std::string& sql, uint64_t key) { appendValues(sql, key); },
        [](std::string& sql, CreatureRow const& row)
        {
            appendValues(sql, row.band, row.fights, row.deaths, toFixed(row.seconds, ValueScale), toFixed(row.danger, ScoreScale), row.updated);
        });

    rows += saveTable(m_prices, PriceCap, PriceTable, PriceKeys, PriceColumns, *buffer, work,
        [](std::string& sql, uint64_t key) { appendValues(sql, key); },
        [](std::string& sql, PriceRow const& row)
        {
            appendValues(sql, row.sold, row.expired, row.price, row.lastPosted, row.updated);
        });

    rows += saveTable(m_quests, QuestCap, QuestTable, QuestKeys, QuestColumns, *buffer, work,
        [](std::string& sql, uint64_t key) { appendValues(sql, key); },
        [](std::string& sql, QuestRow const& row)
        {
            appendValues(sql, row.accepted, row.completed, row.abandoned, toFixed(row.minutes, ValueScale), toFixed(row.score, ScoreScale), row.updated);
        });

    if (work == 0)
        return;

    // one batch that the database runs on one of its own threads
    CharacterDatabase.addQueryBuffer(std::move(buffer));
    m_savedRows.fetch_add(rows, std::memory_order_relaxed);
}

//////////////////////////////////////////////////////////////////////////////////////////
// The learning rule

float BotMemory::weightOf(uint32_t outcomesBefore) const
{
    // the plain mean of the first outcomes, then the learn rate
    const float mean = 1.0f / (static_cast<float>(outcomesBefore) + 1.0f);
    return std::max(m_learnRate.load(std::memory_order_relaxed), mean);
}

float BotMemory::learn(float average, float outcome, uint32_t outcomesBefore) const
{
    return average + (outcome - average) * weightOf(outcomesBefore);
}

float BotMemory::scoreOf(float average, uint32_t outcomes)
{
    return std::clamp(average + OptimismBonus / (1.0f + static_cast<float>(outcomes)), 0.0f, 1.0f);
}

bool BotMemory::explores() const
{
    const uint32_t percent = m_explorePercent.load(std::memory_order_relaxed);
    return percent != 0 && isEnabled() && Util::getRandomUInt(99) < percent;
}

size_t BotMemory::choose(std::span<float const> scores) const
{
    if (scores.empty())
        return 0;

    if (explores())
        return Util::getRandomUInt(static_cast<uint32_t>(scores.size()) - 1);

    size_t best = 0;
    for (size_t i = 1; i < scores.size(); ++i)
    {
        if (scores[i] > scores[best])
            best = i;
    }

    return best;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Dungeons

void BotMemory::noteDungeonVisit(uint32_t mapId, uint8_t difficulty, DungeonOutcome outcome, uint32_t wipes, uint32_t minutes)
{
    if (!isEnabled())
        return;

    float value = 0.0f;
    if (outcome == DungeonOutcome::Finished)
        value = 1.0f;
    else if (outcome == DungeonOutcome::BossesLeft)
        value = 0.5f;

    value = std::max(0.0f, value - WipeCost * static_cast<float>(std::min<uint32_t>(wipes, 5)));

    m_dungeons.change(dungeonRowKey(mapId, difficulty), timeNow(), [this, value, outcome, wipes, minutes](DungeonRow& row)
    {
        row.score = learn(row.score, value, row.visits);
        ++row.visits;
        row.wipes += wipes;
        row.minutes += minutes;

        if (outcome == DungeonOutcome::Finished)
            ++row.finished;
        else if (outcome == DungeonOutcome::BossesLeft)
            ++row.bossesLeft;
        else
            ++row.givenUp;
    });

    m_dungeonVisits.fetch_add(1, std::memory_order_relaxed);
}

float BotMemory::dungeonScore(uint32_t mapId, uint8_t difficulty) const
{
    DungeonRow row;
    if (!isEnabled() || !m_dungeons.find(dungeonRowKey(mapId, difficulty), row) || row.visits == 0)
        return UnknownScore;

    const float score = scoreOf(row.score, row.visits);
    return row.visits < BadSamples ? std::max(score, UnknownScore) : score;
}

bool BotMemory::isBadDungeon(uint32_t mapId, uint8_t difficulty) const
{
    DungeonRow row;
    if (!isEnabled() || !m_dungeons.find(dungeonRowKey(mapId, difficulty), row))
        return false;

    return row.visits >= BadSamples && row.score < BadScore;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Places in a dungeon

uint32_t BotMemory::placeKey(float x, float y)
{
    // (the maps reach 17067 yards from their middle: 534 squares, moved up to stay positive)
    const int32_t column = std::clamp(static_cast<int32_t>(std::floor(x / PlaceCell)) + 2048, 0, 4095);
    const int32_t row = std::clamp(static_cast<int32_t>(std::floor(y / PlaceCell)) + 2048, 0, 4095);
    return (static_cast<uint32_t>(column) << 12) | static_cast<uint32_t>(row);
}

void BotMemory::notePull(uint32_t mapId, uint32_t place, uint32_t packSize, bool boss)
{
    if (!isEnabled())
        return;

    m_places.change(placeRowKey(mapId, place), timeNow(), [this, packSize, boss](PlaceRow& row)
    {
        if (packSize != 0)
            row.packSize = learn(row.packSize, static_cast<float>(packSize), row.packSize > 0.0f ? row.pulls : 0);

        ++row.pulls;
        if (boss)
            ++row.bossTries;
    });
}

void BotMemory::noteWipeAt(uint32_t mapId, uint32_t place)
{
    if (!isEnabled())
        return;

    m_places.change(placeRowKey(mapId, place), timeNow(), [this](PlaceRow& row)
    {
        row.risk = learn(row.risk, 1.0f, row.wipes + row.kills);
        ++row.wipes;
    });
}

void BotMemory::noteKillAt(uint32_t mapId, uint32_t place, bool boss)
{
    if (!isEnabled())
        return;

    m_places.change(placeRowKey(mapId, place), timeNow(), [this, boss](PlaceRow& row)
    {
        row.risk = learn(row.risk, 0.0f, row.wipes + row.kills);
        ++row.kills;
        if (boss)
            ++row.bossKills;
    });
}

float BotMemory::placeScore(uint32_t mapId, uint32_t place) const
{
    PlaceRow row;
    if (!isEnabled() || !m_places.find(placeRowKey(mapId, place), row) || row.wipes + row.kills == 0)
        return UnknownScore;

    return scoreOf(1.0f - row.risk, row.wipes + row.kills);
}

bool BotMemory::isDeadlyPlace(uint32_t mapId, uint32_t place) const
{
    PlaceRow row;
    if (!isEnabled() || !m_places.find(placeRowKey(mapId, place), row))
        return false;

    return row.wipes >= DeadlyWipes && row.risk >= DeadlyRisk;
}

uint32_t BotMemory::wipeLimitAt(uint32_t mapId, uint32_t place, uint32_t configured) const
{
    PlaceRow row;
    if (configured <= 1 || !isEnabled() || !m_places.find(placeRowKey(mapId, place), row))
        return configured;

    if (row.wipes < DeadlyWipes || row.risk < DeadlyRisk)
        return configured;

    // now and then a group gets all its tries: it may be better equipped than the ones before
    if (explores())
        return configured;

    if (row.wipes >= HopelessWipes && row.risk >= HopelessRisk)
        return 1;

    return configured - 1;
}

float BotMemory::packSizeAt(uint32_t mapId, uint32_t place) const
{
    PlaceRow row;
    if (!isEnabled() || !m_places.find(placeRowKey(mapId, place), row))
        return 0.0f;

    return row.packSize;
}

BossExpectation BotMemory::bossExpectation(uint32_t mapId, uint32_t place) const
{
    BossExpectation expectation;

    PlaceRow row;
    if (isEnabled() && m_places.find(placeRowKey(mapId, place), row))
    {
        expectation.tries = row.bossTries;
        expectation.kills = row.bossKills;
    }

    return expectation;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Hunting grounds

uint32_t BotMemory::groundKey(uint32_t mapId, float x, float y)
{
    const int32_t column = std::clamp(static_cast<int32_t>(std::floor(x / GroundCell)) + 128, 0, 255);
    const int32_t row = std::clamp(static_cast<int32_t>(std::floor(y / GroundCell)) + 128, 0, 255);
    return ((mapId & 0xFFFFu) << 16) | (static_cast<uint32_t>(column) << 8) | static_cast<uint32_t>(row);
}

uint8_t BotMemory::levelBand(uint32_t level)
{
    return static_cast<uint8_t>(std::min<uint32_t>(level / LevelsPerBand, BandCount - 1));
}

void BotMemory::noteGround(uint32_t ground, uint8_t band, uint32_t kills, uint32_t deaths, uint32_t minutes)
{
    if (!isEnabled() || (kills == 0 && deaths == 0 && minutes == 0))
        return;

    m_grounds.change(groundRowKey(ground, band), timeNow(), [this, kills, deaths, minutes](GroundRow& row)
    {
        row.kills += kills;
        row.deaths += deaths;
        row.minutes += minutes;

        row.openKills += kills;
        row.openDeaths += deaths;
        row.openMinutes += minutes;
        if (row.openMinutes < GroundWindow)
            return;

        // enough hunting for a number that says something: one outcome
        const float killsPerHour = static_cast<float>(row.openKills) * 60.0f / static_cast<float>(row.openMinutes);
        const float deathsPerKill = std::min(1.0f, static_cast<float>(row.openDeaths) / static_cast<float>(std::max<uint32_t>(row.openKills, 1)));

        row.killsPerHour = learn(row.killsPerHour, killsPerHour, row.samples);
        row.deathsPerKill = learn(row.deathsPerKill, deathsPerKill, row.samples);
        ++row.samples;

        row.openKills = 0;
        row.openDeaths = 0;
        row.openMinutes = 0;
    });
}

float BotMemory::groundScore(uint32_t ground, uint8_t band) const
{
    GroundRow row;
    if (!isEnabled() || !m_grounds.find(groundRowKey(ground, band), row) || row.samples == 0)
        return UnknownScore;

    const float productive = row.killsPerHour / (row.killsPerHour + HalfKillsPerHour);
    const float safe = 1.0f / (1.0f + DeathsPerKillScale * row.deathsPerKill);
    return scoreOf(MiddleScore * productive + MiddleScore * safe, row.samples);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Creatures

void BotMemory::noteFight(uint32_t entry, uint32_t level, uint32_t seconds, bool botDied)
{
    if (!isEnabled() || entry == 0)
        return;

    const uint8_t band = levelBand(level);
    const float outcome = botDied ? 1.0f : 0.0f;

    m_creatures.change(entry, timeNow(), [this, band, seconds, outcome, botDied](CreatureRow& row)
    {
        row.danger = learn(row.danger, outcome, row.fights);
        if (seconds != 0)
            row.seconds = learn(row.seconds, static_cast<float>(seconds), row.seconds > 0.0f ? row.fights : 0);

        ++row.fights;
        if (botDied)
            ++row.deaths;

        row.band = band;
    });

    // what is usual at this level: a slow average over all creatures
    const uint32_t fights = m_bandFights[band].load(std::memory_order_relaxed);
    const float weight = std::max(BandRate, 1.0f / (static_cast<float>(fights) + 1.0f));
    const float average = m_bandDanger[band].load(std::memory_order_relaxed);
    m_bandDanger[band].store(average + (outcome - average) * weight, std::memory_order_relaxed);
    if (fights < 1000000)
        m_bandFights[band].store(fights + 1, std::memory_order_relaxed);
}

float BotMemory::dangerOf(uint32_t entry) const
{
    CreatureRow row;
    if (!isEnabled() || !m_creatures.find(entry, row))
        return 0.0f;

    return row.danger;
}

bool BotMemory::isDangerous(uint32_t entry, uint32_t level) const
{
    CreatureRow row;
    if (!isEnabled() || !m_creatures.find(entry, row) || row.fights < DangerFights)
        return false;

    const float usual = m_bandDanger[levelBand(level)].load(std::memory_order_relaxed);
    if (row.danger < DangerMargin + DangerFactor * usual)
        return false;

    return !explores();
}

float BotMemory::fightSecondsOf(uint32_t entry) const
{
    CreatureRow row;
    if (!isEnabled() || !m_creatures.find(entry, row))
        return 0.0f;

    return row.seconds;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Auction prices

void BotMemory::noteAuctionPosted(uint32_t itemId, uint64_t pricePerPiece)
{
    if (!isEnabled() || itemId == 0 || pricePerPiece == 0)
        return;

    const uint32_t posted = toCopper(static_cast<double>(pricePerPiece));
    m_prices.change(itemId, timeNow(), [posted](PriceRow& row)
    {
        row.lastPosted = posted;
    });
}

void BotMemory::noteAuction(uint32_t itemId, uint64_t pricePerPiece, bool sold)
{
    if (!isEnabled() || itemId == 0)
        return;

    m_prices.change(itemId, timeNow(), [this, pricePerPiece, sold](PriceRow& row)
    {
        const double asked = pricePerPiece != 0 ? static_cast<double>(pricePerPiece) : static_cast<double>(row.lastPosted);
        if (asked >= 1.0)
        {
            // it sold: a little more may do too. Nobody wanted it: clearly less.
            const double target = asked * (sold ? SoldStep : ExpiredStep);
            if (row.price == 0)
            {
                row.price = toCopper(target);
            }
            else
            {
                const double weight = static_cast<double>(weightOf(row.sold + row.expired));
                row.price = toCopper(static_cast<double>(row.price) + (target - static_cast<double>(row.price)) * weight);
            }
        }

        if (sold)
            ++row.sold;
        else
            ++row.expired;
    });
}

uint64_t BotMemory::priceOf(uint32_t itemId) const
{
    PriceRow row;
    if (!isEnabled() || !m_prices.find(itemId, row) || row.price == 0)
        return 0;

    if (explores())
        return 0;

    return row.price;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Quests

void BotMemory::noteQuest(uint32_t questId, QuestOutcome outcome, uint32_t minutes)
{
    if (!isEnabled() || questId == 0)
        return;

    m_quests.change(questId, timeNow(), [this, outcome, minutes](QuestRow& row)
    {
        if (outcome == QuestOutcome::Accepted)
        {
            ++row.accepted;
            return;
        }

        const bool isCompleted = outcome == QuestOutcome::Completed;
        row.score = learn(row.score, isCompleted ? 1.0f : 0.0f, row.completed + row.abandoned);

        if (isCompleted)
        {
            if (minutes != 0)
                row.minutes = learn(row.minutes, static_cast<float>(minutes), row.minutes > 0.0f ? row.completed : 0);

            ++row.completed;
        }
        else
        {
            ++row.abandoned;
        }
    });
}

float BotMemory::questScore(uint32_t questId) const
{
    QuestRow row;
    if (!isEnabled() || !m_quests.find(questId, row) || row.completed + row.abandoned == 0)
        return UnknownScore;

    const uint32_t outcomes = row.completed + row.abandoned;
    const float score = scoreOf(row.score, outcomes);
    return outcomes < BadSamples ? std::max(score, UnknownScore) : score;
}

bool BotMemory::isBadQuest(uint32_t questId) const
{
    QuestRow row;
    if (!isEnabled() || !m_quests.find(questId, row))
        return false;

    return row.completed + row.abandoned >= BadSamples && row.score < BadScore;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Statistics

std::string BotMemory::describe() const
{
    std::string line = "TestBots : memory: dungeons ";
    line += std::to_string(m_dungeons.size());
    line += " (visits ";
    line += std::to_string(m_dungeonVisits.load(std::memory_order_relaxed));
    line += "), places ";
    line += std::to_string(m_places.size());
    line += ", grounds ";
    line += std::to_string(m_grounds.size());
    line += ", creatures ";
    line += std::to_string(m_creatures.size());
    line += ", prices ";
    line += std::to_string(m_prices.size());
    line += ", quests ";
    line += std::to_string(m_quests.size());
    line += ", saved rows ";
    line += std::to_string(m_savedRows.load(std::memory_order_relaxed));
    return line;
}
