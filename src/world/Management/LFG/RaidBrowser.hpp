/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "LFG.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <string>

class Player;

/// What the raid browser shows of one player
struct RaidBrowserPlayer
{
    uint64_t guid = 0;
    uint8_t level = 0;
    uint8_t playerClass = 0;
    uint8_t race = 0;
    std::array<uint8_t, 3> talents{};
    uint32_t armor = 0;
    uint32_t spellDamage = 0;
    uint32_t spellHealing = 0;
    uint32_t critMelee = 0;
    uint32_t critRanged = 0;
    uint32_t critSpell = 0;
    float manaRegen = 0.0f;
    float manaRegenCombat = 0.0f;
    uint32_t attackPower = 0;
    uint32_t agility = 0;
    uint32_t maxHealth = 0;
    uint32_t maxMana = 0;
    float averageItemLevel = 0.0f;
    uint32_t defense = 0;
    uint32_t dodge = 0;
    uint32_t block = 0;
    uint32_t parry = 0;
    uint32_t haste = 0;
    uint32_t expertise = 0;
    uint32_t areaId = 0;

    bool operator==(RaidBrowserPlayer const&) const = default;
};

/// The list of players and groups that look for others for a raid. Nobody is put together here: the
/// players read the list and invite each other. The data of a player is only read by the update of that
/// player, and nothing outside of this class is called while its lock is held.
class RaidBrowser
{
    RaidBrowser() = default;
    ~RaidBrowser() = default;

public:
    static RaidBrowser& getInstance();

    RaidBrowser(RaidBrowser&&) = delete;
    RaidBrowser(RaidBrowser const&) = delete;
    RaidBrowser& operator=(RaidBrowser&&) = delete;
    RaidBrowser& operator=(RaidBrowser const&) = delete;

    /// Lists the player, or the group it leads. False when this is no request for the raid browser or
    /// the client has none; otherwise the client got its answer.
    bool join(Player& player, uint8_t roles, LfgDungeonSet const& dungeons, std::string const& comment);
    /// False when the player is not listed
    bool leave(Player& player);
    void setComment(Player& player, std::string const& comment);
    /// Tells the client again that it is listed. False when it is not.
    bool sendStatus(Player& player);

    /// The player looks at the list of a raid, until stopSearch()
    void startSearch(Player& player, uint32_t dungeonId);
    void stopSearch(Player& player);

    /// Called by the update of every player
    void updatePlayer(Player& player, uint32_t timePassed);
    void removePlayer(uint64_t guid);

private:
    struct Listing
    {
        LfgDungeonSet dungeons;
        uint8_t roles = 0;
        std::string comment;
        uint32_t team = 0;
        uint64_t groupGuid = 0;                             ///< 0: listed alone
        std::map<uint32_t, uint64_t> instances;             ///< the instances the player is bound to, by dungeon
        std::map<uint64_t, RaidBrowserPlayer> players;      ///< the listed player and the members of the group
    };

    struct Search
    {
        uint32_t dungeonId = 0;
        uint32_t sentRevision = 0;
    };

    void refreshListing(Player& player);
    void refreshMember(Player& player, uint64_t groupGuid);
    void sendList(Player& player);

    static constexpr uint32_t UpdateInterval = 5000;        // ms

    std::mutex m_mutex;
    std::map<uint64_t, Listing> m_listings;                 ///< by the guid of the player that listed itself
    std::map<uint64_t, Search> m_searches;
    uint32_t m_revision = 1;                                ///< goes up with every change of a listing
    std::atomic<bool> m_isInUse = false;                    ///< somebody is listed or searches
};

#define sRaidBrowser RaidBrowser::getInstance()
