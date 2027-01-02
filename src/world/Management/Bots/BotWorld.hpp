/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "BotCombat.hpp"
#include "Utilities/LocationVector.hpp"

#include <array>
#include <cstdint>
#include <random>
#include <span>
#include <unordered_map>
#include <utility>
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

    /// no food (or no drink) is sold there
    inline constexpr uint32_t NoFoodLevel = 0xFFFFFFFF;

    /// a vendor of food or drink in a town
    struct FoodVendorSpot
    {
        LocationVector pos;
        uint32_t foodLevel = NoFoodLevel;   // the lowest level that a food it sells asks for
        uint32_t drinkLevel = NoFoodLevel;  // ... and a drink
    };

    struct TownSpot
    {
        uint32_t mapId = 0;
        LocationVector pos;
        uint32_t teams = 0;     // who is welcome
        std::vector<LocationVector> points;   // where its service npcs stand
        std::vector<FoodVendorSpot> foodPoints;     // its vendors of food and drink, see keepFoodVendors()
        std::vector<std::pair<uint32_t, LocationVector>> vendors;   // its vendors by entry, only until keepFoodVendors()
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

    /// a place in an instance where creatures stand
    struct RoutePoint
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        bool boss = false;      // a boss stands here
        uint32_t entry = 0;     // ... this one
    };

    /// a lever to press, or a creature to talk to, when an instance does not go on by itself
    struct EventPoint
    {
        uint32_t entry = 0;
        bool isObject = false;
        LocationVector pos;
    };

    /// The places of an instance where creatures stand, from its spawns. A group walks from
    /// one to the next: the creatures of an instance are only in the world around players,
    /// so what is far away cannot be looked for among the creatures that are there.
    struct DungeonRoute
    {
        static constexpr size_t Limit = 256;    // a group keeps one bit for every place
        static constexpr size_t EventLimit = 128;   // ... and for every lever and talker

        std::vector<RoutePoint> points;
        std::vector<EventPoint> events;
        uint32_t bosses = 0;
    };

    /// what everybody can open, without a trade and without a tool (the kind of a skill lock)
    bool isCommonLock(uint32_t lockType);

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

    /// how good the equipment is that a bot is given
    enum class GearTier : uint8_t
    {
        World,      // one of the best few uncommon or rare items of its level for every slot
        Instance,   // the best of them
        TopRaid     // at the highest level: epic items of a modest item level too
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
        /// ... and when there is none, the nearest one of the map with a way that is not too dangerous for its level
        [[nodiscard]] GrindSpot const* nearestGrind(uint32_t mapId, LocationVector const& pos, uint32_t level, uint32_t teamBit) const;
        [[nodiscard]] TownSpot const* pickCity(uint32_t teamBit, std::mt19937& rng, int32_t mapId = -1) const;
        [[nodiscard]] TownSpot const* nearestTown(uint32_t mapId, LocationVector const& pos, uint32_t teamBit, float maxDistance) const;

        /// The nearest vendor that sells what a character of this level wants of food and
        /// drink. One that has both kinds wanted is taken before a nearer one that has one.
        [[nodiscard]] FoodVendorSpot const* nearestFoodVendor(uint32_t mapId, LocationVector const& pos, uint32_t teamBit, float maxDistance, uint32_t level, bool wantsFood, bool wantsDrink) const;

        /// World thread, once, after build(): of the vendors of every town those are kept for
        /// which `sells` says that they sell food or drink, with the lowest level each asks for.
        void keepFoodVendors(bool (*sells)(uint32_t entry, uint32_t& foodLevel, uint32_t& drinkLevel));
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

        /// On the straight way there stand creatures above that level that attack the side of the
        /// bot. The first and the last 60 yards do not count.
        [[nodiscard]] bool leadsThroughDanger(uint32_t mapId, LocationVector const& from, LocationVector const& to, uint32_t maxLevel, uint32_t teamBit) const;
        [[nodiscard]] DungeonSpot const* pickDungeon(std::mt19937& rng) const;

        /// The creature is a boss of an instance: its death is the end of one of the encounters
        /// of a map. (any thread, after build())
        [[nodiscard]] static bool isEncounterBoss(uint32_t entry);

        /// a dungeon the parties of the bots go to (any thread)
        [[nodiscard]] bool hasDungeon(uint32_t mapId) const;
        /// a raid that needs no quest or key to get in
        [[nodiscard]] DungeonSpot const* pickRaid(std::mt19937& rng) const;

        /// level, class spells, weapon skills and equipment for that level (map thread, in world)
        void prepareCharacter(Player& player, uint32_t level) const;

        /// the places of the creatures of an instance, nullptr: not known (any thread)
        [[nodiscard]] DungeonRoute const* routeOf(uint32_t mapId) const;

        /// Equipment for the level, the class and the role of the bot, in every slot its
        /// class uses. What it wears and what is as good or better stays. (map thread, in
        /// world, not in a fight)
        void equip(Player& player, CombatRole role, GearTier tier) const;

    private:
        void collectEvents(uint32_t mapId, std::vector<EventPoint>& events) const;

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

        // the slots a table of equipment is kept for
        static constexpr size_t GearKinds = 15;
        static constexpr size_t GearChoices = 12;
        static constexpr size_t GearClasses = 12;
        static constexpr size_t GearRoles = 3;

        /// the best items of one slot for a class, a role and a level, the best first, 0: no more
        using GearList = std::array<uint32_t, GearChoices>;

        void equipPlain(Player& player, uint32_t level) const;
        void buildGearTables(uint32_t levelCap);
        [[nodiscard]] GearList const* gearChoices(uint8_t classId, CombatRole role, size_t kind, uint32_t level, bool top) const;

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
        std::unordered_map<uint64_t, std::array<uint8_t, 2>> m_dangers;     // map and cell -> highest level of what attacks the Alliance, the Horde
        std::vector<ClassSpell> m_classSpells[16];
        std::vector<GearItem> m_gear[32];       // by inventory type
        uint32_t m_levelCap = 0;
        std::unordered_map<uint32_t, DungeonRoute> m_routes;    // by map
        std::vector<GearList> m_gearTable;      // by class, role, slot and level
        std::vector<GearList> m_gearTableTop;   // by class, role and slot: the highest level, with epic items
        std::vector<GearItem> m_ammo[2];        // arrows, bullets: by required level
    };
}
