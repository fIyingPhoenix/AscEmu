/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Platform/SymbolVisibility.hpp"
#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>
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
// Characters that play by themselves, to put load on a realm without clients: they walk
// around, attack the creatures near them, cast their spells and loot what they kill.
// A bot is a normal Player with a normal WorldSession that has no network socket. It has
// its own characters in the database (account ids from BotAccountBase up, no row in the
// accounts table) and takes every code path a player takes.
//
// This is a load and regression tool. The bots do not quest, trade, group or use trainers.

namespace Bots
{
    /// account ids of the bots, far above anything the logon server hands out
    inline constexpr uint32_t BotAccountBase = 0x70000000u;
    inline constexpr uint32_t MaxBots = 5000;

    /// what a bot remembers between two updates, owned by its session
    struct BotState
    {
        uint32_t thinkTimer = 0;            // ms until the bot decides again
        uint32_t wanderTimer = 0;           // ms until the next walk
        uint32_t moveTimer = 0;             // ms until a new move order may be given
        uint32_t deadTimer = 0;             // ms the bot has been dead
        uint32_t lootTimer = 0;             // ms left to reach the corpse
        uint32_t healTimer = 0;             // ms until the bot may heal itself again
        uint64_t targetGuid = 0;
        uint64_t lootGuid = 0;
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
    };

    struct Totals
    {
        uint32_t bots = 0;
        uint32_t inWorld = 0;
        uint64_t kills = 0;
        uint64_t casts = 0;
        uint64_t lootedItems = 0;
        uint64_t lootedCopper = 0;
        uint64_t deaths = 0;
        uint64_t walks = 0;
    };
}

class SERVER_DECL BotMgr
{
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

    /// world thread: logins, map changes, the log line
    void update(uint32_t diff);

    /// map thread, from Player::Update
    void updateBot(Player& bot, Bots::BotState& state, uint32_t diff);

    /// a session with a bot state is being deleted
    void onSessionDestroyed(WorldSession const* session);

    /// no bot is touched after this (server shutdown)
    void shutdown();

    [[nodiscard]] Bots::Totals getTotals() const;
    /// "map 0 layer 0: 12 bots" lines for .bot status
    [[nodiscard]] std::vector<std::string> describeDistribution() const;

private:
    struct Record
    {
        uint32_t accountId = 0;
        uint32_t guidLow = 0;
        WorldSession* session = nullptr;    // nullptr: not started
        uint32_t loginDelay = 0;            // ms until the login may be asked for
        uint32_t loginWait = 0;             // ms since the login was asked for
        bool loginRequested = false;
    };

    uint32_t addBots(uint32_t count);
    bool createCharacter(Record& record, uint32_t index);
    void startSession(Record& record);

    void rebuildSpells(Player& bot, Bots::BotState& state) const;
    Unit* findTarget(Player& bot) const;
    bool tryLoot(Player& bot, Bots::BotState& state);
    void fight(Player& bot, Bots::BotState& state, Unit& victim);
    void wander(Player& bot, Bots::BotState& state);
    void moveNear(Player& bot, Bots::BotState& state, Unit const& target, float distance);

    mutable std::recursive_mutex m_mutex;
    std::vector<Record> m_records;          // every bot character, by index
    bool m_initialized = false;
    bool m_stopped = false;
    uint32_t m_logTimer = 0;
    bool m_logging = false;
    std::atomic<uint32_t> m_requested = 0;

    std::atomic<uint64_t> m_kills = 0;
    std::atomic<uint64_t> m_casts = 0;
    std::atomic<uint64_t> m_lootedItems = 0;
    std::atomic<uint64_t> m_lootedCopper = 0;
    std::atomic<uint64_t> m_deaths = 0;
    std::atomic<uint64_t> m_walks = 0;
};

#define sBotMgr BotMgr::getInstance()
