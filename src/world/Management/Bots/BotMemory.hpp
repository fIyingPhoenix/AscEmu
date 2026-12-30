/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

//////////////////////////////////////////////////////////////////////////////////////////
// What the test bots have learned from what happened to them
//
// The bots decide by rules. This is what they remember of how it went: a small table for
// every kind of decision, kept over a restart in the character database. The code that
// decides tells the memory how something ended (note...) and asks it before the next
// decision (...Score, dangerOf, priceOf): outcome, number, another decision.
//
// - dungeons, by map and difficulty: how visits ended, the wipes, the minutes
// - places in a dungeon, by map and a square of 32 yards: pulls, wipes, kills, the size of
//   the packs, the tries and kills of a boss that stands there
// - hunting grounds, by map, a square of 256 yards and five levels: kills, deaths, minutes
// - creatures, by entry: fights, deaths of the bot in them, their length
// - auction prices, by item: the price per piece that sold and the one that did not
// - quests, by id: accepted, completed, abandoned, the minutes they took
//
// The learning rule is the same everywhere. An outcome is a number, the memory keeps its
// moving average:
//     average += (outcome - average) * weight
// The weight is BotMemory.LearnRate, and 1 / (outcomes so far + 1) while that is larger: the
// first outcomes make a plain mean, later ones count LearnRate percent each, so what
// happened lately weighs more than what happened long ago.
//
// A score goes from 0 (bad) to 1 (good). Something the bots know little of gets a bonus of
// 0.25 / (1 + outcomes) on top, so it is tried before something that is known to be
// average. Something they know nothing of has the score UnknownScore (0.75): the middle,
// 0.5, and the whole bonus. And explores() is true for BotMemory.ExplorePercent of the
// decisions: that one is made without the memory, so that a bad number does not stay
// for ever because nobody goes there again.
// With the same outcomes in the same order the numbers are the same. Only explores() and
// choose() roll dice.
//
// Threads:
// - note... and the questions are asked from the threads of all maps. Every table is cut
//   into 16 parts with a mutex each, chosen by the key: a question locks one of them for one
//   lookup and copies the row out. Nothing else is locked while one is held, no reference
//   leaves the table, and a question allocates nothing. (One lock for readers and writers
//   per table would be taken by every map for every creature a bot looks at; 16 short ones
//   do not meet.)
// - start, update and shutdown are for the world thread. The rows that have changed are
//   written every BotMemory.SaveMinutes in one batch that the database runs on its own
//   threads: no map waits for it.
//
// A table holds a fixed number of rows at most. When it is full the rows that have not
// changed for the longest time go, here and in the database.

namespace Bots
{
    /// how a visit of a group to a dungeon ended
    enum class DungeonOutcome : uint8_t
    {
        Finished,       // every boss it knows of is dead
        BossesLeft,     // a boss dead, others alive
        GivenUp         // no boss dead
    };

    enum class QuestOutcome : uint8_t
    {
        Accepted,
        Completed,
        Abandoned
    };

    /// BotMemory in bots.conf
    struct MemorySettings
    {
        bool enabled = true;            // off: nothing is noted, every question gets the answer for "not known"
        uint32_t learnRate = 15;        // percent a new outcome counts, 1 - 50
        uint32_t explorePercent = 10;   // share of the decisions made without the memory, 0 - 50
        uint32_t saveMinutes = 5;       // minutes between two saves, 1 - 60
        bool reset = false;             // forget everything at the start
    };

    /// what the bots know of a boss at a place
    struct BossExpectation
    {
        uint32_t tries = 0;             // pulls of a boss there
        uint32_t kills = 0;             // ... and how many of them ended with it dead
    };

    /// The rows of a table, in parts with a lock each. Every row type starts with `updated`
    /// (unix time of its last change) and `dirty` (changed since it was saved).
    template <typename Row>
    class MemoryTable
    {
    public:
        /// copies the row out, false: there is none (any thread)
        bool find(uint64_t key, Row& row) const
        {
            Shard const& shard = m_shards[shardOf(key)];
            std::lock_guard<std::mutex> guard(shard.mutex);

            const auto itr = shard.rows.find(key);
            if (itr == shard.rows.end())
                return false;

            row = itr->second;
            return true;
        }

        /// changes the row under its lock, a new one when there is none (any thread)
        template <typename Change>
        void change(uint64_t key, uint32_t now, Change&& apply)
        {
            Shard& shard = m_shards[shardOf(key)];
            std::lock_guard<std::mutex> guard(shard.mutex);

            Row& row = shard.rows[key];
            apply(row);
            row.updated = now;
            row.dirty = true;
        }

        /// a row as it was read from the database
        void load(uint64_t key, Row const& row)
        {
            Shard& shard = m_shards[shardOf(key)];
            std::lock_guard<std::mutex> guard(shard.mutex);
            shard.rows[key] = row;
        }

        [[nodiscard]] size_t size() const
        {
            size_t count = 0;
            for (Shard const& shard : m_shards)
            {
                std::lock_guard<std::mutex> guard(shard.mutex);
                count += shard.rows.size();
            }
            return count;
        }

        void clear()
        {
            for (Shard& shard : m_shards)
            {
                std::lock_guard<std::mutex> guard(shard.mutex);
                shard.rows.clear();
            }
        }

        /// Calls visit(key, row) for every row that changed since the last call. The lock of
        /// the row is held: visit only copies.
        template <typename Visit>
        void takeDirty(Visit&& visit)
        {
            for (Shard& shard : m_shards)
            {
                std::lock_guard<std::mutex> guard(shard.mutex);
                for (auto& [key, row] : shard.rows)
                {
                    if (!row.dirty)
                        continue;

                    row.dirty = false;
                    visit(key, row);
                }
            }
        }

        /// More rows than `cap`: the ones that changed longest ago go, down to nine tenths
        /// of it, so that this is not done again at once. Their keys are added to `removed`.
        void evict(size_t cap, std::vector<uint64_t>& removed)
        {
            if (size() <= cap)
                return;

            std::vector<std::pair<uint32_t, uint64_t>> ages;
            for (Shard const& shard : m_shards)
            {
                std::lock_guard<std::mutex> guard(shard.mutex);
                for (const auto& [key, row] : shard.rows)
                    ages.emplace_back(row.updated, key);
            }

            const size_t keep = cap - cap / 10;
            if (ages.size() <= keep)
                return;

            const size_t drop = ages.size() - keep;
            std::nth_element(ages.begin(), ages.begin() + static_cast<std::ptrdiff_t>(drop), ages.end());

            for (size_t i = 0; i < drop; ++i)
            {
                const uint64_t key = ages[i].second;
                Shard& shard = m_shards[shardOf(key)];
                std::lock_guard<std::mutex> guard(shard.mutex);

                // (one that changed in between stays: it is not old any more)
                const auto itr = shard.rows.find(key);
                if (itr == shard.rows.end() || itr->second.updated != ages[i].first)
                    continue;

                shard.rows.erase(itr);
                removed.push_back(key);
            }
        }

    private:
        static constexpr size_t ShardCount = 16;

        struct Shard
        {
            mutable std::mutex mutex;       // leaf: nothing else is locked while it is held
            std::unordered_map<uint64_t, Row> rows;
        };

        /// the highest four bits of the mixed key: keys that follow each other spread out
        [[nodiscard]] static size_t shardOf(uint64_t key)
        {
            return static_cast<size_t>((key * 0x9E3779B97F4A7C15ull) >> 60);
        }

        std::array<Shard, ShardCount> m_shards;
    };

    class BotMemory
    {
    private:
        BotMemory() = default;
        ~BotMemory() = default;

    public:
        static BotMemory& getInstance();

        BotMemory(BotMemory&&) = delete;
        BotMemory(BotMemory const&) = delete;
        BotMemory& operator=(BotMemory&&) = delete;
        BotMemory& operator=(BotMemory const&) = delete;

        /// the score of what the bots know nothing of: the middle and the whole bonus
        static constexpr float UnknownScore = 0.75f;

        /// World thread, once, when the character database is up: makes the tables that are
        /// missing and reads them.
        void start(MemorySettings const& settings);

        /// World thread: writes what has changed, every BotMemory.SaveMinutes.
        void update(uint32_t diff);

        /// Writes what has changed and notes nothing after it. To be called while the
        /// character database still takes queries: what is queued after it has stopped is
        /// dropped.
        void shutdown();

        [[nodiscard]] bool isEnabled() const { return m_active.load(std::memory_order_relaxed); }

        /// True for BotMemory.ExplorePercent of the calls: this decision is made without the
        /// memory. (any thread)
        [[nodiscard]] bool explores() const;

        /// The index of the highest score, the first of them when several are equal; any index
        /// when explores() says so. scores.size() when the list is empty. (any thread)
        [[nodiscard]] size_t choose(std::span<float const> scores) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Dungeons

        /// a visit of a group has ended, told by the one who goes first
        void noteDungeonVisit(uint32_t mapId, uint8_t difficulty, DungeonOutcome outcome, uint32_t wipes, uint32_t minutes);

        /// 0 (never finished) - 1 (always finished without a wipe), UnknownScore: no visit yet.
        /// Not below UnknownScore before the fifth visit: a few bad ones say little.
        [[nodiscard]] float dungeonScore(uint32_t mapId, uint8_t difficulty) const;

        /// Five visits or more, and they ended badly (the average of them is below 0.3):
        /// one to leave out while there is another. No dice here, see explores().
        [[nodiscard]] bool isBadDungeon(uint32_t mapId, uint8_t difficulty) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Places in a dungeon

        /// the square of 32 yards a position lies in, the `place` of the functions below
        [[nodiscard]] static uint32_t placeKey(float x, float y);

        /// the group pulls a pack of that many creatures there, a boss among them or not
        void notePull(uint32_t mapId, uint32_t place, uint32_t packSize, bool boss);
        /// the group died there
        void noteWipeAt(uint32_t mapId, uint32_t place);
        /// the group won a fight there, against a boss or not
        void noteKillAt(uint32_t mapId, uint32_t place, bool boss);

        /// 0 (every fight there was a wipe) - 1 (none was), UnknownScore: no fight there yet
        [[nodiscard]] float placeScore(uint32_t mapId, uint32_t place) const;

        /// Three wipes or more there and every second fight lost: a group goes there fully
        /// rested only.
        [[nodiscard]] bool isDeadlyPlace(uint32_t mapId, uint32_t place) const;

        /// Wipes in a row after which a group leaves the place out: `configured`, one less at
        /// a deadly place, 1 at one where three of four fights were lost (six wipes or more).
        [[nodiscard]] uint32_t wipeLimitAt(uint32_t mapId, uint32_t place, uint32_t configured) const;

        /// creatures in a pack there on average, 0: not known
        [[nodiscard]] float packSizeAt(uint32_t mapId, uint32_t place) const;

        [[nodiscard]] BossExpectation bossExpectation(uint32_t mapId, uint32_t place) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Hunting grounds

        /// the square of 256 yards of a continent a position lies in
        [[nodiscard]] static uint32_t groundKey(uint32_t mapId, float x, float y);
        /// five levels make a band: what is safe at 20 is not safe at 12
        [[nodiscard]] static uint8_t levelBand(uint32_t level);

        /// Kills, deaths and minutes of bots of that band there, in any pieces (a kill when it
        /// happens, the minutes when the bot leaves). They are collected, and every ten
        /// minutes of hunting make one outcome.
        void noteGround(uint32_t ground, uint8_t band, uint32_t kills, uint32_t deaths, uint32_t minutes);

        /// 0 (no kills, many deaths) - 1 (many kills, no deaths), UnknownScore: not known.
        /// Half of it is the kills per hour (40 give 0.25), half the deaths per kill (one in
        /// ten gives 0.25).
        [[nodiscard]] float groundScore(uint32_t ground, uint8_t band) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Creatures

        /// a fight of a bot of that level with a creature has ended: with the bot dead or not
        void noteFight(uint32_t entry, uint32_t level, uint32_t seconds, bool botDied);

        /// 0 (no bot died in a fight with it, or not known) - 1 (every bot did)
        [[nodiscard]] float dangerOf(uint32_t entry) const;

        /// Five fights or more with it, and bots die in them far more often than in the fights
        /// of bots of that level on average (twice as often and 0.15 on top). False when
        /// explores() says so: the number of a creature that is never fought never gets better.
        [[nodiscard]] bool isDangerous(uint32_t entry, uint32_t level) const;

        /// seconds a fight with it takes on average, 0: not known
        [[nodiscard]] float fightSecondsOf(uint32_t entry) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Auction prices (copper for one piece)

        /// a bot has posted the item at that buyout
        void noteAuctionPosted(uint32_t itemId, uint64_t pricePerPiece);

        /// An auction of the item has sold or come back. price 0: the one it was posted at
        /// last. A sale moves the learned price to 5 percent above that price, an auction
        /// nobody wanted to 15 percent below it.
        void noteAuction(uint32_t itemId, uint64_t pricePerPiece, bool sold);

        /// The price to post at, 0: not known (the rule of the auction code decides). 0 too
        /// when explores() says so: the rule gets its try, and its outcome is learned from.
        [[nodiscard]] uint64_t priceOf(uint32_t itemId) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Quests

        /// minutes: from accepted to completed, 0: not known. Only looked at for Completed.
        void noteQuest(uint32_t questId, QuestOutcome outcome, uint32_t minutes);

        /// 0 (always abandoned) - 1 (always completed), UnknownScore: never completed or abandoned.
        /// Not below UnknownScore before the fifth outcome.
        [[nodiscard]] float questScore(uint32_t questId) const;

        /// Completed or abandoned five times or more, and mostly abandoned (the average is
        /// below 0.3): one to leave out while there is another. No dice here, see explores().
        [[nodiscard]] bool isBadQuest(uint32_t questId) const;

        //////////////////////////////////////////////////////////////////////////////////////////
        // Statistics

        /// "TestBots : memory: dungeons N (visits V), places N, grounds N, creatures N,
        /// prices N, quests N, saved rows N"
        [[nodiscard]] std::string describe() const;

    private:
        struct DungeonRow
        {
            uint32_t updated = 0;
            bool dirty = false;
            uint32_t visits = 0;
            uint32_t finished = 0;
            uint32_t bossesLeft = 0;
            uint32_t givenUp = 0;
            uint32_t wipes = 0;
            uint32_t minutes = 0;
            float score = 0.0f;         // average of: finished 1, bosses left 0.5, given up 0, less 0.1 a wipe
        };

        struct PlaceRow
        {
            uint32_t updated = 0;
            bool dirty = false;
            uint32_t pulls = 0;
            uint32_t wipes = 0;
            uint32_t kills = 0;
            uint32_t bossTries = 0;
            uint32_t bossKills = 0;
            float packSize = 0.0f;      // average
            float risk = 0.0f;          // average of: wipe 1, fight won 0
        };

        struct GroundRow
        {
            uint32_t updated = 0;
            bool dirty = false;
            uint32_t kills = 0;
            uint32_t deaths = 0;
            uint32_t minutes = 0;
            uint32_t samples = 0;       // outcomes of ten minutes
            float killsPerHour = 0.0f;  // average
            float deathsPerKill = 0.0f; // average
            uint32_t openKills = 0;     // collected for the next outcome, not saved
            uint32_t openDeaths = 0;
            uint32_t openMinutes = 0;
        };

        struct CreatureRow
        {
            uint32_t updated = 0;
            bool dirty = false;
            uint32_t fights = 0;
            uint32_t deaths = 0;
            uint8_t band = 0;           // the level band of the bot that fought it last
            float seconds = 0.0f;       // average
            float danger = 0.0f;        // average of: the bot died 1, it did not 0
        };

        struct PriceRow
        {
            uint32_t updated = 0;
            bool dirty = false;
            uint32_t sold = 0;
            uint32_t expired = 0;
            uint32_t price = 0;         // the learned one
            uint32_t lastPosted = 0;
        };

        struct QuestRow
        {
            uint32_t updated = 0;
            bool dirty = false;
            uint32_t accepted = 0;
            uint32_t completed = 0;
            uint32_t abandoned = 0;
            float minutes = 0.0f;       // average, of the completed ones
            float score = 0.0f;         // average of: completed 1, abandoned 0
        };

        static constexpr size_t BandCount = 32;

        /// what one more outcome counts, see the top of the file
        [[nodiscard]] float weightOf(uint32_t outcomesBefore) const;
        /// the moving average after one more outcome
        [[nodiscard]] float learn(float average, float outcome, uint32_t outcomesBefore) const;
        /// the average with the bonus for what is known little of, 0 - 1
        [[nodiscard]] static float scoreOf(float average, uint32_t outcomes);

        [[nodiscard]] bool createTables() const;
        void forget();
        void load();
        void save();

        std::atomic<bool> m_active = false;         // started, enabled and not shut down
        std::atomic<float> m_learnRate = 0.15f;     // 0.01 - 0.5
        std::atomic<uint32_t> m_explorePercent = 10;
        uint32_t m_saveInterval = 300000;           // ms (world thread)
        uint32_t m_saveTimer = 0;                   // ms (world thread)
        bool m_started = false;                     // (world thread)
        std::mutex m_saveMutex;                     // one save at a time: the last one may come from another thread

        MemoryTable<DungeonRow> m_dungeons;         // by map and difficulty
        MemoryTable<PlaceRow> m_places;             // by map and place
        MemoryTable<GroundRow> m_grounds;           // by ground and level band
        MemoryTable<CreatureRow> m_creatures;       // by entry
        MemoryTable<PriceRow> m_prices;             // by item
        MemoryTable<QuestRow> m_quests;             // by quest

        // how often a bot of a level band dies in a fight, over all creatures. Two map threads
        // that write at once lose one of the two outcomes of thousands: that is accepted.
        std::array<std::atomic<float>, BandCount> m_bandDanger{};
        std::array<std::atomic<uint32_t>, BandCount> m_bandFights{};

        std::atomic<uint64_t> m_dungeonVisits = 0;
        std::atomic<uint64_t> m_savedRows = 0;
    };
}

#define sBotMemory Bots::BotMemory::getInstance()
