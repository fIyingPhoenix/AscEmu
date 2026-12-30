/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <cstdint>
#include <random>
#include <span>
#include <vector>

class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// Where test bots can live: built once from the creature spawns of the world database.
//
// - grind spots: places on the continents with normal, attackable creatures of one level
// - towns: places with vendors, innkeepers, trainers (a town with many of them is a city)
// - dungeons: 5 player instances with the place in front of their door
//
// And what a character needs to live there: the level, the spells of its class trainers and
// equipment of that level.

namespace Bots
{
    inline constexpr uint32_t TeamBitAlliance = 1;
    inline constexpr uint32_t TeamBitHorde = 2;

    struct GrindSpot
    {
        uint32_t mapId = 0;
        LocationVector pos;
        uint32_t level = 1;
        uint32_t teams = 0;     // who may attack the creatures here
    };

    struct TownSpot
    {
        uint32_t mapId = 0;
        LocationVector pos;
        uint32_t teams = 0;     // who is welcome
        std::vector<LocationVector> points;   // where its service npcs stand
        uint32_t npcCount = 0;
    };

    struct DungeonSpot
    {
        uint32_t mapId = 0;
        LocationVector entrance;    // inside
        uint32_t outsideMapId = 0;
        LocationVector outside;     // in front of the door
        bool hasDoor = false;
        LocationVector door;        // the door itself: where a player walks in
        uint32_t level = 1;
    };

    struct FlightMasterSpot
    {
        uint32_t mapId = 0;
        LocationVector pos;
        uint32_t teams = 0;     // who it talks to
    };

    struct AuctioneerSpot
    {
        uint32_t mapId = 0;
        LocationVector pos;
        uint32_t teams = 0;     // who it talks to
        uint32_t entry = 0;     // its creature entry: the auction house hangs on it
    };

    struct MailboxSpot
    {
        uint32_t mapId = 0;
        LocationVector pos;
    };

    /// one creature or game object of the continents with its place, for the quests of the bots
    struct SpawnRef
    {
        uint32_t entry = 0;
        uint32_t mapId = 0;
        LocationVector pos;
        uint32_t friendly = 0;  // the teams it is a friend of
    };

    class BotWorld
    {
    public:
        /// reads the spawns, once (world thread, after the world database is loaded)
        void build(uint32_t levelCap);

        [[nodiscard]] bool isReady() const { return m_ready; }
        [[nodiscard]] size_t grindSpotCount() const { return m_grind.size(); }
        [[nodiscard]] size_t dungeonCount() const { return m_dungeons.size(); }
        [[nodiscard]] size_t raidCount() const { return m_raids.size(); }

        /// any place of the world for that team
        [[nodiscard]] GrindSpot const* pickGrind(uint32_t teamBit, std::mt19937& rng, int32_t mapId = -1) const;
        /// another place on the same map, a walk away and of about the same level
        [[nodiscard]] GrindSpot const* pickGrindNear(uint32_t mapId, LocationVector const& pos, uint32_t level, uint32_t teamBit, std::mt19937& rng) const;
        [[nodiscard]] TownSpot const* pickCity(uint32_t teamBit, std::mt19937& rng, int32_t mapId = -1) const;
        [[nodiscard]] TownSpot const* nearestTown(uint32_t mapId, LocationVector const& pos, uint32_t teamBit, float maxDistance) const;
        /// who is welcome at a place: the teams of the towns around it, both when there is none
        [[nodiscard]] uint32_t teamsAround(uint32_t mapId, LocationVector const& pos, float range) const;
        /// the flight masters on the continents, for the travel network
        [[nodiscard]] std::vector<FlightMasterSpot> const& flightMasters() const { return m_flightMasters; }
        /// the auctioneers and the mailboxes on the continents, for the trade of the bots
        [[nodiscard]] std::vector<AuctioneerSpot> const& auctioneers() const { return m_auctioneers; }
        [[nodiscard]] std::vector<MailboxSpot> const& mailboxes() const { return m_mailboxes; }
        /// Every creature of the continents, sorted by entry, and the game objects that give
        /// quests. Only kept when the bots quest, and only until their quest table is made.
        [[nodiscard]] std::vector<SpawnRef> const& creatureSpawns() const { return m_creatureSpawns; }
        [[nodiscard]] std::vector<SpawnRef> const& questObjectSpawns() const { return m_questObjectSpawns; }
        /// the part of such a list with one entry
        [[nodiscard]] static std::span<SpawnRef const> spawnsOf(std::vector<SpawnRef> const& spawns, uint32_t entry);
        /// the quest table is made: the two lists are not needed any more
        void releaseSpawnLists();
        [[nodiscard]] DungeonSpot const* pickDungeon(std::mt19937& rng) const;
        /// a raid that needs no quest or key to get in
        [[nodiscard]] DungeonSpot const* pickRaid(std::mt19937& rng) const;

        /// level, class spells, weapon skills and equipment for that level (map thread, in world)
        void prepareCharacter(Player& player, uint32_t level) const;

    private:
        struct ClassSpell
        {
            uint32_t level;
            uint32_t spellId;
        };

        struct GearItem
        {
            uint32_t requiredLevel;
            uint32_t itemId;
        };

        void equip(Player& player, uint32_t level) const;

        bool m_ready = false;
        std::vector<GrindSpot> m_grind;
        std::vector<TownSpot> m_towns;
        std::vector<size_t> m_cities;           // indexes into m_towns
        std::vector<DungeonSpot> m_dungeons;
        std::vector<DungeonSpot> m_raids;
        std::vector<FlightMasterSpot> m_flightMasters;
        std::vector<AuctioneerSpot> m_auctioneers;
        std::vector<MailboxSpot> m_mailboxes;
        std::vector<SpawnRef> m_creatureSpawns;
        std::vector<SpawnRef> m_questObjectSpawns;
        std::vector<ClassSpell> m_classSpells[16];
        std::vector<GearItem> m_gear[32];       // by inventory type
    };
}
