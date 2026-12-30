/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "RaidBrowser.hpp"

#include "LFGMgr.hpp"
#include "Management/Group.h"
#include "Management/ItemInterface.h"
#include "Map/Maps/InstanceMgr.hpp"
#include "Objects/Item.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Packets/SmsgUpdateLfgList.h"
#include "Server/WorldConfig.h"
#include "Server/World.h"
#include "Server/WorldSession.h"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"

#include <algorithm>
#include <set>

using namespace AscEmu::Packets;

namespace
{
    WDB::Structures::LFGDungeonEntry const* getRaid(uint32_t dungeonId)
    {
        const auto* dungeon = sLFGDungeonStore.lookupEntry(dungeonId);
        return dungeon != nullptr && dungeon->type == LFG_TYPE_RAID ? dungeon : nullptr;
    }

    bool canListFor(Player& player, WDB::Structures::LFGDungeonEntry const& raid)
    {
        auto* session = player.getSession();
        if (raid.expansion >= 2 && !session->HasFlag(ACCOUNT_FLAG_XPACK_02))
            return false;
        if (raid.expansion == 1 && !session->HasFlag(ACCOUNT_FLAG_XPACK_01) && !session->HasFlag(ACCOUNT_FLAG_XPACK_02))
            return false;

        return player.getLevel() >= raid.minlevel && player.getLevel() <= raid.maxlevel;
    }

    std::array<uint8_t, 3> getTalentPointsPerTab(Player& player)
    {
        std::array<uint8_t, 3> points{};
        const uint32_t* tabs = getTalentTabPages(player.getClass());
        for (const auto& [talentId, rank] : player.getActiveSpec().getTalents())
        {
            const auto* talent = sTalentStore.lookupEntry(talentId);
            if (talent == nullptr)
                continue;

            for (size_t i = 0; i < points.size(); ++i)
                if (tabs[i] == talent->talentTree)
                    points[i] = static_cast<uint8_t>(points[i] + rank + 1);     // the first rank is 0
        }
        return points;
    }

    float getAverageItemLevel(Player& player)
    {
        uint32_t sum = 0;
        uint32_t slots = 0;
        for (int16_t slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
        {
            if (slot == EQUIPMENT_SLOT_BODY || slot == EQUIPMENT_SLOT_TABARD)
                continue;

            const auto* item = player.getItemInterface()->GetInventoryItem(slot);
            if (item != nullptr)
                sum += item->getItemProperties()->ItemLevel;

            // an empty off hand does not count, the weapon can need both hands
            if (item != nullptr || slot != EQUIPMENT_SLOT_OFFHAND)
                ++slots;
        }
        return static_cast<float>(sum) / static_cast<float>(slots);
    }

    RaidBrowserPlayer readPlayer(Player& player)
    {
        RaidBrowserPlayer data;
        data.guid = player.getGuid();
        data.level = static_cast<uint8_t>(player.getLevel());
        data.playerClass = player.getClass();
        data.race = player.getRace();
        data.talents = getTalentPointsPerTab(player);
        data.armor = player.getResistance(SCHOOL_NORMAL);
        for (uint8_t school = SCHOOL_HOLY; school <= SCHOOL_ARCANE; ++school)
            data.spellDamage = std::max(data.spellDamage, player.getModDamageDonePositive(school));
        data.spellHealing = player.getModHealingDone();
        data.critMelee = player.getCombatRating(CR_CRIT_MELEE);
        data.critRanged = player.getCombatRating(CR_CRIT_RANGED);
        data.critSpell = player.getCombatRating(CR_CRIT_SPELL);
        // per second here, per 5 seconds in the window
        data.manaRegen = std::max(0.0f, player.getManaRegeneration() * 5.0f);
        data.manaRegenCombat = std::max(0.0f, player.getManaRegenerationWhileCasting() * 5.0f);
        const int32_t melee = static_cast<int32_t>(player.getAttackPower()) + player.getAttackPowerMods();
        const int32_t ranged = player.getRangedAttackPower() + player.getRangedAttackPowerMods();
        data.attackPower = static_cast<uint32_t>(std::max({ 0, melee, ranged }));
        data.agility = player.getStat(STAT_AGILITY);
        data.maxHealth = player.getMaxHealth();
        data.maxMana = player.getMaxPower(POWER_TYPE_MANA);
        data.averageItemLevel = getAverageItemLevel(player);
        data.defense = player.getCombatRating(CR_DEFENSE_SKILL);
        data.dodge = player.getCombatRating(CR_DODGE);
        data.block = player.getCombatRating(CR_BLOCK);
        data.parry = player.getCombatRating(CR_PARRY);
        data.haste = player.getCombatRating(CR_HASTE_SPELL);
        data.expertise = player.getCombatRating(CR_EXPERTISE);
        data.areaId = player.getAreaId();
        return data;
    }

    void sendJoinResult(Player& player, LfgJoinResult result)
    {
        player.getSession()->sendLfgJoinResult(LfgJoinResultData(result));
    }

    /// The client keeps the status of a player alone and that of a group apart
    void sendListed(Player& player, bool asGroup, LfgDungeonSet const& dungeons, std::string const& comment)
    {
        // with the type in the highest byte, like the client sends them
        LfgDungeonSet entries;
        for (const uint32_t dungeonId : dungeons)
            if (const auto* raid = getRaid(dungeonId))
                entries.insert(raid->Entry());

        const LfgUpdateData data(LFG_UPDATETYPE_JOIN_RAIDBROWSER, entries, comment);
        if (asGroup)
            player.getSession()->sendLfgUpdateParty(data);
        else
            player.getSession()->sendLfgUpdatePlayer(data);
    }

    void sendNotListed(Player& player, bool asGroup)
    {
        const LfgUpdateData data(LFG_UPDATETYPE_LEAVE_RAIDBROWSER);
        if (asGroup)
            player.getSession()->sendLfgUpdateParty(data);
        else
            player.getSession()->sendLfgUpdatePlayer(data);
    }

    /// The window of the client takes no more, and the length has 9 bits in the packet of 4.x
    std::string cutComment(std::string const& comment)
    {
        return comment.substr(0, 255);
    }

    bool isLeader(Player& player, Group& group)
    {
        const auto* leader = group.GetLeader();
        return leader != nullptr && leader->guid == player.getGuidLow();
    }
}

RaidBrowser& RaidBrowser::getInstance()
{
    static RaidBrowser instance;
    return instance;
}

bool RaidBrowser::join(Player& player, uint8_t roles, LfgDungeonSet const& dungeons, std::string const& comment)
{
    if (!SmsgUpdateLfgList::isSupported(player.getSession()->getClientProtocol()))
        return false;

    // raids together with dungeons are refused by the dungeon finder
    if (dungeons.empty() || !std::ranges::all_of(dungeons, [](uint32_t id) { return getRaid(id) != nullptr; }))
        return false;

    Group* group = player.getGroup();
    if (group != nullptr && (group->isLFGGroup() || !isLeader(player, *group)))
    {
        sendJoinResult(player, LFG_JOIN_FAILED);
        return true;
    }

    if (sLfgMgr.GetState(group != nullptr ? group->GetID() : player.getGuid()) != LFG_STATE_NONE)
    {
        sendJoinResult(player, LFG_JOIN_FAILED);
        return true;
    }

    LfgDungeonSet allowed;
    for (const uint32_t dungeonId : dungeons)
        if (canListFor(player, *getRaid(dungeonId)))
            allowed.insert(dungeonId);

    roles &= ROLE_TANK | ROLE_HEALER | ROLE_DAMAGE;
    if (allowed.empty() || (group == nullptr && roles == ROLE_NONE))
    {
        sendJoinResult(player, LFG_JOIN_NOT_MEET_REQS);
        return true;
    }

    {
        std::lock_guard guard(m_mutex);
        Listing& listing = m_listings[player.getGuid()];
        listing = Listing{};
        listing.dungeons = allowed;
        listing.roles = roles;
        listing.comment = cutComment(comment);
        listing.team = player.getTeam();
        listing.groupGuid = group != nullptr ? group->GetGUID() : 0;
        m_isInUse = true;
        ++m_revision;
    }

    refreshListing(player);

    sendJoinResult(player, LFG_JOIN_OK);
    sendListed(player, group != nullptr, allowed, cutComment(comment));
    return true;
}

bool RaidBrowser::leave(Player& player)
{
    bool asGroup = false;
    {
        std::lock_guard guard(m_mutex);
        const auto itr = m_listings.find(player.getGuid());
        if (itr == m_listings.end())
            return false;

        asGroup = itr->second.groupGuid != 0;
        m_listings.erase(itr);
        m_isInUse = !m_listings.empty() || !m_searches.empty();
        ++m_revision;
    }

    sendNotListed(player, asGroup);
    return true;
}

void RaidBrowser::setComment(Player& player, std::string const& comment)
{
    std::lock_guard guard(m_mutex);
    const auto itr = m_listings.find(player.getGuid());
    if (itr == m_listings.end())
        return;

    itr->second.comment = cutComment(comment);
    ++m_revision;
}

bool RaidBrowser::sendStatus(Player& player)
{
    LfgDungeonSet dungeons;
    std::string comment;
    bool asGroup = false;
    {
        std::lock_guard guard(m_mutex);
        const auto itr = m_listings.find(player.getGuid());
        if (itr == m_listings.end())
            return false;

        dungeons = itr->second.dungeons;
        comment = itr->second.comment;
        asGroup = itr->second.groupGuid != 0;
    }

    sendListed(player, asGroup, dungeons, comment);
    return true;
}

void RaidBrowser::startSearch(Player& player, uint32_t dungeonId)
{
    if (!SmsgUpdateLfgList::isSupported(player.getSession()->getClientProtocol()) || getRaid(dungeonId) == nullptr)
        return;

    {
        std::lock_guard guard(m_mutex);
        m_searches[player.getGuid()] = Search{ .dungeonId = dungeonId };
        m_isInUse = true;
    }

    sendList(player);
}

void RaidBrowser::stopSearch(Player& player)
{
    std::lock_guard guard(m_mutex);
    m_searches.erase(player.getGuid());
    m_isInUse = !m_listings.empty() || !m_searches.empty();
}

void RaidBrowser::updatePlayer(Player& player, uint32_t timePassed)
{
    if (!m_isInUse)
        return;

    if (player.m_raidBrowserTimer > timePassed)
    {
        player.m_raidBrowserTimer -= timePassed;
        return;
    }
    player.m_raidBrowserTimer = UpdateInterval;

    refreshListing(player);
    if (Group* group = player.getGroup())
        refreshMember(player, group->GetGUID());
    sendList(player);
}

void RaidBrowser::removePlayer(uint64_t guid)
{
    std::lock_guard guard(m_mutex);
    m_searches.erase(guid);
    size_t removed = m_listings.erase(guid);
    for (auto& [_, listing] : m_listings)
        removed += listing.players.erase(guid);

    if (removed != 0)
        ++m_revision;
    m_isInUse = !m_listings.empty() || !m_searches.empty();
}

void RaidBrowser::refreshListing(Player& player)
{
    LfgDungeonSet dungeons;
    {
        std::lock_guard guard(m_mutex);
        const auto itr = m_listings.find(player.getGuid());
        if (itr == m_listings.end())
            return;

        dungeons = itr->second.dungeons;
    }

    // Only the leader of a normal group stays listed: who has joined the group of somebody else has
    // found what it looked for.
    Group* group = player.getGroup();
    if (group != nullptr && (group->isLFGGroup() || !isLeader(player, *group)))
    {
        leave(player);
        return;
    }

    const uint64_t groupGuid = group != nullptr ? group->GetGUID() : 0;
    std::set<uint64_t> members;
    if (group != nullptr)
    {
        std::lock_guard groupGuard(group->getLock());
        for (uint32_t i = 0; i < group->GetSubGroupCount(); ++i)
            for (const auto* member : group->GetSubGroup(i)->getGroupMembers())
                members.insert(WoWGuid(member->guid, 0, HIGHGUID_TYPE_PLAYER).getRawGuid());
    }
    members.insert(player.getGuid());

    std::map<uint32_t, uint64_t> instances;
    for (const uint32_t dungeonId : dungeons)
    {
        const auto* raid = getRaid(dungeonId);
        if (raid == nullptr || raid->map < 0)
            continue;

        const auto* bind = player.getBoundInstance(static_cast<uint32_t>(raid->map), InstanceDifficulty::Difficulties(raid->difficulty));
        if (bind != nullptr && bind->save != nullptr)
            instances[dungeonId] = bind->save->getInstanceId();
    }

    const RaidBrowserPlayer data = readPlayer(player);

    bool groupChanged = false;
    bool wasGroup = false;
    std::string comment;
    {
        std::lock_guard guard(m_mutex);
        const auto itr = m_listings.find(player.getGuid());
        if (itr == m_listings.end())
            return;

        Listing& listing = itr->second;
        bool changed = false;

        wasGroup = listing.groupGuid != 0;
        groupChanged = wasGroup != (groupGuid != 0);
        comment = listing.comment;
        if (listing.groupGuid != groupGuid)
        {
            listing.groupGuid = groupGuid;
            changed = true;
        }

        changed |= std::erase_if(listing.players, [&members](auto const& entry) { return !members.contains(entry.first); }) != 0;

        if (listing.instances != instances)
        {
            listing.instances = std::move(instances);
            changed = true;
        }

        RaidBrowserPlayer& stored = listing.players[data.guid];
        if (stored != data)
        {
            stored = data;
            changed = true;
        }

        if (changed)
            ++m_revision;
    }

    // alone before and the leader of a group now, or the other way round
    if (groupChanged)
    {
        sendNotListed(player, wasGroup);
        sendListed(player, groupGuid != 0, dungeons, comment);
    }
}

void RaidBrowser::refreshMember(Player& player, uint64_t groupGuid)
{
    const auto findListing = [this, groupGuid]() -> Listing*
    {
        for (auto& [_, listing] : m_listings)
            if (listing.groupGuid == groupGuid)
                return &listing;
        return nullptr;
    };

    {
        std::lock_guard guard(m_mutex);
        if (findListing() == nullptr)
            return;
    }

    const RaidBrowserPlayer data = readPlayer(player);

    std::lock_guard guard(m_mutex);
    if (Listing* listing = findListing())
    {
        RaidBrowserPlayer& stored = listing->players[data.guid];
        if (stored != data)
        {
            stored = data;
            ++m_revision;
        }
    }
}

void RaidBrowser::sendList(Player& player)
{
    const uint32_t team = player.getTeam();
    SmsgUpdateLfgList managedPacket;
    managedPacket.searcherGuid = player.getGuid();
    {
        std::lock_guard guard(m_mutex);
        const auto itr = m_searches.find(player.getGuid());
        if (itr == m_searches.end() || itr->second.sentRevision == m_revision)
            return;

        Search& search = itr->second;
        search.sentRevision = m_revision;

        managedPacket.dungeonType = LFG_TYPE_RAID;
        managedPacket.dungeonId = search.dungeonId;

        for (const auto& [ownerGuid, listing] : m_listings)
        {
            if (!listing.dungeons.contains(search.dungeonId))
                continue;
            if (listing.team != team && !worldConfig.player.isInterfactionGroupEnabled)
                continue;

            const auto instance = listing.instances.find(search.dungeonId);
            const uint64_t instanceId = instance != listing.instances.end() ? instance->second : 0;
            const bool isGroup = listing.groupGuid != 0;

            if (isGroup)
                managedPacket.groups.push_back({ .guid = listing.groupGuid, .comment = listing.comment, .instanceId = instanceId });

            for (const auto& [guid, data] : listing.players)
            {
                const bool isOwner = guid == ownerGuid;

                SmsgUpdateLfgList::PlayerEntry entry;
                entry.data = data;
                entry.comment = isGroup ? std::string() : listing.comment;
                entry.groupGuid = listing.groupGuid;
                entry.isGroupLeader = isGroup && isOwner;
                entry.roles = isOwner ? static_cast<uint8_t>(listing.roles | (isGroup ? ROLE_LEADER : ROLE_NONE)) : static_cast<uint8_t>(ROLE_NONE);
                entry.instanceId = instanceId;
                managedPacket.players.push_back(std::move(entry));
            }
        }
    }

    player.getSession()->sendManagedPacket(managedPacket);
}
