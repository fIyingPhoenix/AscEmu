/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Management/LFG/PremadeGroupMgr.hpp"

#include "Logging/Log.hpp"
#include "Logging/Logger.hpp"
#include "Management/ObjectMgr.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Server/Packets/SmsgLfgListApplicantListUpdate.h"
#include "Server/Packets/SmsgLfgListApplicationStatusUpdate.h"
#include "Server/Packets/SmsgLfgListSearchResultUpdate.h"
#include "Server/Packets/SmsgLfgListUpdateStatus.h"
#include "Server/World.h"
#include "Server/WorldSession.h"
#include "Storage/WDB/WDC1File.hpp"
#include "Utilities/Strings.hpp"
#include "WoWGuid.hpp"

#include <algorithm>
#include <initializer_list>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>

using namespace AscEmu::Packets;
using namespace PremadeGroup;

namespace
{
    /// No group has more members than this, whatever the activity allows
    constexpr uint32_t GROUP_SIZE_LIMIT = 40;

    /// Seconds a listing waits for the new leader after its leader left the group
    constexpr int64_t LEADER_GONE_GRACE_SECONDS = 5;

    int64_t getNow()
    {
        return static_cast<int64_t>(UNIXTIME);
    }

    uint32_t getRemainingSeconds(int64_t startTime, int64_t lifetime, int64_t now)
    {
        const int64_t remaining = startTime + lifetime - now;
        return remaining > 0 ? static_cast<uint32_t>(remaining) : 0;
    }

    bool isRequestTextValid(ListingRequest const& request)
    {
        return !request.name.empty()
            && request.name.size() <= MAX_NAME_LENGTH
            && request.comment.size() <= MAX_COMMENT_LENGTH
            && request.voiceChat.size() <= MAX_VOICE_CHAT_LENGTH;
    }

    std::string makeSearchableText(ListingRequest const& request)
    {
        std::string text = request.name;
        text += ' ';
        text += request.comment;
        AscEmu::Util::Strings::toLowerCase(text);
        return text;
    }

    /// The words of a search text in lower case, at most MAX_SEARCH_WORDS
    std::vector<std::string> splitSearchWords(std::string const& searchText)
    {
        std::string text = searchText;
        AscEmu::Util::Strings::toLowerCase(text);

        std::vector<std::string> words;
        size_t position = 0;
        while (position < text.size() && words.size() < MAX_SEARCH_WORDS)
        {
            const size_t begin = text.find_first_not_of(' ', position);
            if (begin == std::string::npos)
                break;

            size_t end = text.find(' ', begin);
            if (end == std::string::npos)
                end = text.size();

            words.push_back(text.substr(begin, end - begin));
            position = end;
        }
        return words;
    }

    /// The lowest role of a role mask
    uint8_t getFirstRole(uint8_t roleMask)
    {
        for (const uint8_t role : { ROLE_MASK_TANK, ROLE_MASK_HEALER, ROLE_MASK_DAMAGE })
        {
            if ((roleMask & role) != 0)
                return role;
        }
        return 0;
    }

    bool isSingleRole(uint8_t role)
    {
        return role == ROLE_MASK_TANK || role == ROLE_MASK_HEALER || role == ROLE_MASK_DAMAGE;
    }

    bool isTicketOf(Ticket const& ticket, TicketType type)
    {
        return ticket.id != 0 && ticket.type == static_cast<uint32_t>(type);
    }

    /// The tables of the 7.3.5 client that hold the activities, and the columns that are read
    namespace LegionActivityData
    {
        constexpr WDB::WDC1TableSchema ACTIVITY_TABLE = { "GroupFinderActivity.db2", 0xAF32E8CA, 0x3EF2F3BD, 14 };
        constexpr WDB::WDC1TableSchema CATEGORY_TABLE = { "GroupFinderCategory.db2", 0x2FE6EF1A, 0x9213552F, 3 };

        constexpr uint32_t ACTIVITY_FIELD_CATEGORY = 5;
        constexpr uint32_t ACTIVITY_FIELD_GROUP = 6;
        constexpr uint32_t ACTIVITY_FIELD_MIN_LEVEL = 8;
        constexpr uint32_t ACTIVITY_FIELD_MAX_PLAYERS = 13;
    }

    /// Reads one table of the client data. A table that is missing or unreadable is reported once.
    bool loadActivityTable(WDB::WDC1File& file, std::string const& dbcPath, WDB::WDC1TableSchema const& schema)
    {
        std::string error;
        if (file.load(dbcPath + schema.filename, schema, &error))
        {
            sLogger.debug("DB2: {} loaded ({} records, layout 0x{:08X}).", schema.filename, file.getRecordCount(), file.getLayoutHash());
            return true;
        }

        sLogger.failure("DB2: {}: {}", schema.filename, error);
        return false;
    }

    /// Fills the store from the tables of the 7.3.5 client. The store stays empty without the table of activities.
    void loadLegionActivities(ActivityStore& store, std::string const& dbcPath)
    {
        WDB::WDC1File activities;
        if (!loadActivityTable(activities, dbcPath, LegionActivityData::ACTIVITY_TABLE))
            return;

        // Only the ids of the categories are used: an activity of a category the client does not have
        // cannot be chosen. Without the table of categories every activity is taken.
        WDB::WDC1File categories;
        const bool hasCategories = loadActivityTable(categories, dbcPath, LegionActivityData::CATEGORY_TABLE);

        std::unordered_set<uint32_t> categoryIds;
        for (uint32_t record = 0; record < categories.getRecordCount(); ++record)
            categoryIds.insert(categories.getRecordId(record));

        uint32_t skipped = 0;
        for (uint32_t record = 0; record < activities.getRecordCount(); ++record)
        {
            ActivityInfo activity;
            activity.id = activities.getRecordId(record);
            activity.categoryId = activities.getUInt8(record, LegionActivityData::ACTIVITY_FIELD_CATEGORY);
            activity.groupId = activities.getUInt8(record, LegionActivityData::ACTIVITY_FIELD_GROUP);
            activity.minLevel = activities.getUInt8(record, LegionActivityData::ACTIVITY_FIELD_MIN_LEVEL);
            activity.maxPlayers = activities.getUInt8(record, LegionActivityData::ACTIVITY_FIELD_MAX_PLAYERS);
            // filterFlags keeps its default: no column of the table is known to hold the filter bits of a search

            if (hasCategories && categoryIds.find(activity.categoryId) == categoryIds.end())
            {
                ++skipped;
                continue;
            }

            store.addActivity(activity);
        }

        if (skipped != 0)
            sLogger.warning("PremadeGroupMgr : {} group finder activities of an unknown category are skipped.", skipped);
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// ActivityStore

size_t ActivityStore::load()
{
    clear();

    // A client that cannot list a group needs no activity
    WoW::ClientProtocol protocol;
    protocol.expansion = WoW::getServerExpansion();
    if (!isSupported(protocol, Feature::List))
        return 0;

    // the same folder the other client tables are read from
    const std::string dbcPath = sWorld.settings.server.dataDir + "dbc/";

    // Each client keeps its tables in a format of its own. The store stays empty for a client whose
    // format has no reader, every activity id is refused then.
    switch (protocol.expansion)
    {
        case WoW::Expansion::_Legion:
            loadLegionActivities(*this, dbcPath);
            break;
        default:
            sLogger.debug("PremadeGroupMgr : the group finder activities of this client version cannot be read yet.");
            break;
    }

    return m_activities.size();
}

void ActivityStore::addActivity(ActivityInfo const& activity)
{
    if (activity.id == 0)
        return;

    m_activities[activity.id] = activity;
}

void ActivityStore::clear()
{
    m_activities.clear();
}

bool ActivityStore::isActivityKnown(uint32_t activityId) const
{
    return m_activities.find(activityId) != m_activities.end();
}

std::optional<ActivityInfo> ActivityStore::getActivity(uint32_t activityId) const
{
    const auto itr = m_activities.find(activityId);
    if (itr == m_activities.end())
        return std::nullopt;

    return itr->second;
}

size_t ActivityStore::getActivityCount() const
{
    return m_activities.size();
}

//////////////////////////////////////////////////////////////////////////////////////////
// PremadeGroupMgr

PremadeGroupMgr& PremadeGroupMgr::getInstance()
{
    static PremadeGroupMgr mInstance;
    return mInstance;
}

void PremadeGroupMgr::initialize()
{
    const size_t activityCount = m_activityStore.load();
    if (activityCount == 0)
        sLogger.info("PremadeGroupMgr : no group finder activities are loaded, groups can be searched but not listed.");
    else
        sLogger.info("PremadeGroupMgr : {} group finder activities loaded.", activityCount);

    std::lock_guard<std::mutex> guard(m_mutex);
    m_nextTicketId = 1;
    m_expiryTimer = 0;
}

void PremadeGroupMgr::finalize()
{
    std::lock_guard<std::mutex> guard(m_mutex);
    m_listings.clear();
    m_listingByLeader.clear();
    m_listingByGroup.clear();
    m_applications.clear();
    m_applicationsByPlayer.clear();
    m_searchers.clear();
    m_groupEvents.clear();
}

uint64_t PremadeGroupMgr::makePlayerGuid(uint32_t guidLow)
{
    return WoWGuid(guidLow, 0, HIGHGUID_TYPE_PLAYER).getRawGuid();
}

bool PremadeGroupMgr::isActivityKnown(uint32_t activityId) const
{
    return m_activityStore.isActivityKnown(activityId);
}

std::optional<ActivityInfo> PremadeGroupMgr::getActivity(uint32_t activityId) const
{
    return m_activityStore.getActivity(activityId);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Lookups, the mutex is held by the caller

PremadeGroupMgr::Listing* PremadeGroupMgr::findListingByIdLocked(uint32_t listingId)
{
    const auto itr = m_listings.find(listingId);
    return itr != m_listings.end() ? &itr->second : nullptr;
}

PremadeGroupMgr::Listing const* PremadeGroupMgr::findListingByIdLocked(uint32_t listingId) const
{
    const auto itr = m_listings.find(listingId);
    return itr != m_listings.end() ? &itr->second : nullptr;
}

PremadeGroupMgr::Listing* PremadeGroupMgr::findListingLocked(Ticket const& ticket)
{
    if (!isTicketOf(ticket, TICKET_TYPE_LISTING))
        return nullptr;

    return findListingByIdLocked(ticket.id);
}

PremadeGroupMgr::Listing* PremadeGroupMgr::findListingByLeaderLocked(uint32_t leaderGuidLow)
{
    const auto itr = m_listingByLeader.find(leaderGuidLow);
    return itr != m_listingByLeader.end() ? findListingByIdLocked(itr->second) : nullptr;
}

PremadeGroupMgr::Listing const* PremadeGroupMgr::findListingByLeaderLocked(uint32_t leaderGuidLow) const
{
    const auto itr = m_listingByLeader.find(leaderGuidLow);
    return itr != m_listingByLeader.end() ? findListingByIdLocked(itr->second) : nullptr;
}

PremadeGroupMgr::Listing* PremadeGroupMgr::findListingByGroupLocked(uint32_t groupId)
{
    if (groupId == 0)
        return nullptr;

    const auto itr = m_listingByGroup.find(groupId);
    return itr != m_listingByGroup.end() ? findListingByIdLocked(itr->second) : nullptr;
}

PremadeGroupMgr::Application* PremadeGroupMgr::findApplicationLocked(Ticket const& ticket)
{
    if (!isTicketOf(ticket, TICKET_TYPE_APPLICATION))
        return nullptr;

    const auto itr = m_applications.find(ticket.id);
    return itr != m_applications.end() ? &itr->second : nullptr;
}

PremadeGroupMgr::Application const* PremadeGroupMgr::findApplicationLocked(Ticket const& ticket) const
{
    if (!isTicketOf(ticket, TICKET_TYPE_APPLICATION))
        return nullptr;

    const auto itr = m_applications.find(ticket.id);
    return itr != m_applications.end() ? &itr->second : nullptr;
}

uint8_t PremadeGroupMgr::getApplicationStatusLocked(Listing const& listing, uint32_t playerGuidLow) const
{
    const auto playerItr = m_applicationsByPlayer.find(playerGuidLow);
    if (playerItr == m_applicationsByPlayer.end())
        return APPLICATION_STATUS_NONE;

    for (const uint32_t applicationId : playerItr->second)
    {
        const auto itr = m_applications.find(applicationId);
        if (itr != m_applications.end() && itr->second.listingId == listing.ticket.id)
            return itr->second.info.applicationStatus;
    }
    return APPLICATION_STATUS_NONE;
}

SearchResult PremadeGroupMgr::buildSearchResultLocked(Listing const& listing, uint32_t receiverGuidLow, int64_t now) const
{
    SearchResult result;
    result.listingTicket = listing.ticket;
    result.leaderGuid = listing.leaderGuid;
    result.lastTouchedAnyGuid = listing.leaderGuid;
    result.virtualRealmAddress = listing.virtualRealmAddress;
    result.age = now > listing.listedTime ? static_cast<uint32_t>(now - listing.listedTime) : 0;
    result.applicationStatus = getApplicationStatusLocked(listing, receiverGuidLow);
    result.request = listing.request;

    result.members.reserve(listing.members.size());
    for (ListingMember const& member : listing.members)
        result.members.push_back(member.info);

    return result;
}

ListingStatus PremadeGroupMgr::buildListingStatusLocked(Listing const& listing, int64_t now) const
{
    ListingStatus status;
    status.ticket = listing.ticket;
    status.request = listing.request;
    status.remainingSeconds = getRemainingSeconds(listing.touchedTime, LISTING_LIFETIME_SECONDS, now);
    return status;
}

bool PremadeGroupMgr::isListingFullLocked(Listing const& listing, uint32_t memberCount, bool isGroupFull) const
{
    // an activity for more players than the group type holds keeps the group listed, the group grows when the next member joins
    if (listing.activity.maxPlayers != 0)
        return memberCount >= listing.activity.maxPlayers || memberCount >= GROUP_SIZE_LIMIT;

    return isGroupFull;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Collecting what has to be sent, the mutex is held by the caller

void PremadeGroupMgr::notifySearchersLocked(Listing const& listing, bool isDelisted, int64_t now, NotificationList& notifications)
{
    for (auto& [searcherGuidLow, searcher] : m_searchers)
    {
        const auto seenItr = searcher.listingIds.find(listing.ticket.id);
        if (seenItr == searcher.listingIds.end())
            continue;

        Notification notification;
        notification.type = NotificationType::SearchResultUpdate;
        notification.receiverGuidLow = searcherGuidLow;
        notification.groups.push_back(buildSearchResultLocked(listing, searcherGuidLow, now));
        notification.groups.back().isDelisted = isDelisted;
        notifications.push_back(std::move(notification));

        if (isDelisted)
            searcher.listingIds.erase(seenItr);
    }
}

void PremadeGroupMgr::notifyApplicationStatusLocked(Application const& application, Listing const& listing, int64_t now, NotificationList& notifications) const
{
    Notification notification;
    notification.type = NotificationType::ApplicationStatus;
    notification.receiverGuidLow = application.applicantGuidLow;
    notification.applicationTicket = application.info.applicationTicket;
    notification.listingTicket = listing.ticket;
    notification.result = RESULT_OK;
    notification.role = application.invitedRole;
    notification.applicationStatus = application.info.applicationStatus;
    if (application.info.applicationStatus == APPLICATION_STATUS_INVITED)
        notification.inviteExpireSeconds = getRemainingSeconds(application.invitedTime, INVITE_LIFETIME_SECONDS, now);

    notifications.push_back(std::move(notification));
}

void PremadeGroupMgr::notifyApplicantChangeLocked(Application const& application, Listing const& listing, NotificationList& notifications) const
{
    Notification notification;
    notification.type = NotificationType::ApplicantList;
    notification.receiverGuidLow = listing.leaderGuidLow;
    notification.listingTicket = listing.ticket;
    notification.applicants.push_back(application.info);
    notifications.push_back(std::move(notification));
}

void PremadeGroupMgr::notifyListingStatusLocked(Listing const& listing, uint32_t receiverGuidLow, uint8_t reason, bool isListed, int64_t now, NotificationList& notifications) const
{
    Notification notification;
    notification.type = NotificationType::ListingStatus;
    notification.receiverGuidLow = receiverGuidLow;
    notification.listingTicket = listing.ticket;
    notification.request = listing.request;
    notification.remainingSeconds = isListed ? getRemainingSeconds(listing.touchedTime, LISTING_LIFETIME_SECONDS, now) : 0;
    notification.reason = reason;
    notification.isListed = isListed;
    notifications.push_back(std::move(notification));
}

//////////////////////////////////////////////////////////////////////////////////////////
// Changes, the mutex is held by the caller

void PremadeGroupMgr::endApplicationLocked(uint32_t applicationId, ApplicationStatus status, bool tellLeader, bool tellApplicant, int64_t now, NotificationList& notifications)
{
    const auto itr = m_applications.find(applicationId);
    if (itr == m_applications.end())
        return;

    Application& application = itr->second;
    application.info.applicationStatus = status;
    application.info.isNew = false;
    application.info.listed = false;

    if (Listing* listing = findListingByIdLocked(application.listingId))
    {
        if (tellApplicant)
            notifyApplicationStatusLocked(application, *listing, now, notifications);

        if (tellLeader)
            notifyApplicantChangeLocked(application, *listing, notifications);

        std::erase(listing->applicationIds, applicationId);
    }

    const auto playerItr = m_applicationsByPlayer.find(application.applicantGuidLow);
    if (playerItr != m_applicationsByPlayer.end())
    {
        std::erase(playerItr->second, applicationId);
        if (playerItr->second.empty())
            m_applicationsByPlayer.erase(playerItr);
    }

    m_applications.erase(itr);
}

void PremadeGroupMgr::endApplicationsOfPlayerLocked(uint32_t playerGuidLow, uint32_t keptListingId, bool tellApplicant, int64_t now, NotificationList& notifications)
{
    const auto playerItr = m_applicationsByPlayer.find(playerGuidLow);
    if (playerItr == m_applicationsByPlayer.end())
        return;

    // the list of the player changes while his applications end
    const std::vector<uint32_t> applicationIds = playerItr->second;
    for (const uint32_t applicationId : applicationIds)
    {
        const auto itr = m_applications.find(applicationId);
        if (itr == m_applications.end())
            continue;

        if (keptListingId != 0 && itr->second.listingId == keptListingId)
            continue;

        endApplicationLocked(applicationId, APPLICATION_STATUS_CANCELLED, true, tellApplicant, now, notifications);
    }
}

void PremadeGroupMgr::removeListingLocked(uint32_t listingId, uint8_t reason, ApplicationStatus applicationStatus, bool tellLeader, int64_t now, NotificationList& notifications)
{
    const auto itr = m_listings.find(listingId);
    if (itr == m_listings.end())
        return;

    Listing& listing = itr->second;

    // the list of the listing changes while its applications end
    const std::vector<uint32_t> applicationIds = listing.applicationIds;
    for (const uint32_t applicationId : applicationIds)
        endApplicationLocked(applicationId, applicationStatus, false, true, now, notifications);

    notifySearchersLocked(listing, true, now, notifications);

    if (tellLeader)
        notifyListingStatusLocked(listing, listing.leaderGuidLow, reason, false, now, notifications);

    const auto leaderItr = m_listingByLeader.find(listing.leaderGuidLow);
    if (leaderItr != m_listingByLeader.end() && leaderItr->second == listingId)
        m_listingByLeader.erase(leaderItr);

    if (listing.groupId != 0)
    {
        const auto groupItr = m_listingByGroup.find(listing.groupId);
        if (groupItr != m_listingByGroup.end() && groupItr->second == listingId)
            m_listingByGroup.erase(groupItr);
    }

    m_listings.erase(itr);
}

void PremadeGroupMgr::bindGroupLocked(Listing& listing, uint32_t groupId)
{
    if (groupId == 0 || listing.groupId == groupId)
        return;

    if (listing.groupId != 0)
        m_listingByGroup.erase(listing.groupId);

    listing.groupId = groupId;
    m_listingByGroup[groupId] = listing.ticket.id;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Requests of a player

Result PremadeGroupMgr::listGroup(PlayerSnapshot const& leader, GroupSnapshot const& group, ListingRequest const& request, ListingStatus& status)
{
    if (!isRequestTextValid(request))
        return RESULT_FAILED;

    const std::optional<ActivityInfo> activity = getActivity(request.activityId);
    if (!activity.has_value())
        return RESULT_UNKNOWN_ACTIVITY;

    if (!group.isLeader)
        return RESULT_NOT_LEADER;

    if (leader.level < activity->minLevel)
        return RESULT_LEVEL_TOO_LOW;

    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        if (m_listingByLeader.find(leader.guidLow) != m_listingByLeader.end())
            return RESULT_ALREADY_LISTED;

        if (group.groupId != 0 && m_listingByGroup.find(group.groupId) != m_listingByGroup.end())
            return RESULT_ALREADY_LISTED;

        const int64_t now = getNow();

        Listing listing;
        listing.ticket.requesterGuid = leader.guid;
        listing.ticket.id = m_nextTicketId++;
        listing.ticket.type = TICKET_TYPE_LISTING;
        listing.ticket.time = now;
        listing.leaderGuidLow = leader.guidLow;
        listing.leaderGuid = leader.guid;
        listing.leaderGuildId = leader.guildId;
        listing.leaderTeam = leader.team;
        listing.canGroupAcrossTeams = leader.canGroupAcrossTeams;
        listing.virtualRealmAddress = leader.virtualRealmAddress;
        listing.request = request;
        listing.activity = *activity;
        listing.listedTime = now;
        listing.touchedTime = now;
        listing.searchableText = makeSearchableText(request);
        listing.members = group.members;

        if (listing.members.empty())
        {
            ListingMember self;
            self.guidLow = leader.guidLow;
            self.guid = leader.guid;
            self.guildId = leader.guildId;
            self.info.classId = leader.classId;
            listing.members.push_back(self);
        }

        if (isListingFullLocked(listing, static_cast<uint32_t>(listing.members.size()), group.isFull))
            return RESULT_GROUP_FULL;

        // who lists a group no longer looks for one
        endApplicationsOfPlayerLocked(leader.guidLow, 0, true, now, notifications);

        const uint32_t listingId = listing.ticket.id;
        status = buildListingStatusLocked(listing, now);

        m_listingByLeader[leader.guidLow] = listingId;
        if (group.groupId != 0)
        {
            listing.groupId = group.groupId;
            m_listingByGroup[group.groupId] = listingId;
        }
        m_listings.emplace(listingId, std::move(listing));
    }

    sendNotifications(notifications);
    return RESULT_OK;
}

Result PremadeGroupMgr::updateListing(PlayerSnapshot const& leader, Ticket const& ticket, ListingRequest const& request, ListingStatus& status)
{
    if (!isRequestTextValid(request))
        return RESULT_FAILED;

    const std::optional<ActivityInfo> activity = getActivity(request.activityId);
    if (!activity.has_value())
        return RESULT_UNKNOWN_ACTIVITY;

    if (leader.level < activity->minLevel)
        return RESULT_LEVEL_TOO_LOW;

    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        Listing* listing = findListingLocked(ticket);
        if (listing == nullptr)
            return RESULT_NOT_FOUND;

        if (listing->leaderGuidLow != leader.guidLow)
            return RESULT_NOT_LEADER;

        const int64_t now = getNow();
        listing->request = request;
        listing->activity = *activity;
        listing->touchedTime = now;
        listing->searchableText = makeSearchableText(request);
        listing->leaderGuildId = leader.guildId;

        status = buildListingStatusLocked(*listing, now);
        notifySearchersLocked(*listing, false, now, notifications);
    }

    sendNotifications(notifications);
    return RESULT_OK;
}

bool PremadeGroupMgr::delistGroup(uint32_t leaderGuidLow, Ticket const& ticket)
{
    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        const Listing* listing = findListingLocked(ticket);
        if (listing == nullptr || listing->leaderGuidLow != leaderGuidLow)
            return false;

        removeListingLocked(listing->ticket.id, STATUS_REASON_DELISTED, APPLICATION_STATUS_DECLINED_DELISTED, true, getNow(), notifications);
    }

    sendNotifications(notifications);
    return true;
}

bool PremadeGroupMgr::getListingStatus(uint32_t leaderGuidLow, ListingStatus& status) const
{
    std::lock_guard<std::mutex> guard(m_mutex);

    const Listing* listing = findListingByLeaderLocked(leaderGuidLow);
    if (listing == nullptr)
        return false;

    status = buildListingStatusLocked(*listing, getNow());
    return true;
}

void PremadeGroupMgr::search(PlayerSnapshot const& searcher, SearchRequest const& request, std::vector<FoundGroup>& groups, uint16_t& applicationsCount)
{
    groups.clear();
    applicationsCount = 0;

    if (request.searchText.size() > MAX_SEARCH_TEXT_LENGTH || request.activityIds.size() > MAX_SEARCH_ACTIVITIES)
        return;

    if (request.categoryId < 0 || request.subActivityGroupId < 0)
        return;

    const std::vector<std::string> words = splitSearchWords(request.searchText);
    const uint32_t categoryId = static_cast<uint32_t>(request.categoryId);
    const uint32_t activityGroupId = static_cast<uint32_t>(request.subActivityGroupId);
    const uint32_t filter = static_cast<uint32_t>(request.filter);

    std::lock_guard<std::mutex> guard(m_mutex);
    const int64_t now = getNow();

    // the search is remembered for updates as long as there is room for one more player
    Searcher* remembered = nullptr;
    const auto searcherItr = m_searchers.find(searcher.guidLow);
    if (searcherItr != m_searchers.end())
        remembered = &searcherItr->second;
    else if (m_searchers.size() < MAX_REMEMBERED_SEARCHERS)
        remembered = &m_searchers[searcher.guidLow];

    if (remembered != nullptr)
    {
        remembered->time = now;
        remembered->listingIds.clear();
    }

    for (auto const& [listingId, listing] : m_listings)
    {
        if (groups.size() >= MAX_SEARCH_RESULTS)
            break;

        if (listing.leaderGuidLow == searcher.guidLow)
            continue;

        if (categoryId != 0 && listing.activity.categoryId != categoryId)
            continue;

        if (activityGroupId != 0 && listing.activity.groupId != activityGroupId)
            continue;

        if (filter != 0 && listing.activity.filterFlags != 0 && (listing.activity.filterFlags & filter) == 0)
            continue;

        if (!request.activityIds.empty()
            && std::find(request.activityIds.begin(), request.activityIds.end(), listing.activity.id) == request.activityIds.end())
            continue;

        if (listing.leaderTeam != searcher.team && !(listing.canGroupAcrossTeams && searcher.canGroupAcrossTeams))
            continue;

        const bool hasAllWords = std::all_of(words.begin(), words.end(), [&listing](std::string const& word)
        {
            return listing.searchableText.find(word) != std::string::npos;
        });
        if (!hasAllWords)
            continue;

        FoundGroup found;
        found.result = buildSearchResultLocked(listing, searcher.guidLow, now);
        found.result.resultId = static_cast<uint32_t>(groups.size() + 1);
        found.members = listing.members;
        found.leaderGuidLow = listing.leaderGuidLow;
        found.leaderGuildId = listing.leaderGuildId;

        // a private group is shown by the handler to friends and guild mates only: updates of it go to guild mates alone,
        // whether a player is a friend is not known here
        const bool isGuildMate = searcher.guildId != 0 && searcher.guildId == listing.leaderGuildId;
        if (remembered != nullptr && (!listing.request.privateGroup || isGuildMate))
            remembered->listingIds.insert(listingId);

        groups.push_back(std::move(found));
    }

    const auto applicationsItr = m_applicationsByPlayer.find(searcher.guidLow);
    if (applicationsItr != m_applicationsByPlayer.end())
        applicationsCount = static_cast<uint16_t>(applicationsItr->second.size());
}

Result PremadeGroupMgr::applyToGroup(PlayerSnapshot const& applicant, Ticket const& listingTicket, uint32_t activityId,
    std::string const& comment, uint8_t roleMask, ApplyOutcome& outcome)
{
    if (comment.size() > MAX_COMMENT_LENGTH)
        return RESULT_FAILED;

    if (roleMask == 0 || (roleMask & ROLE_MASK_ALL) != roleMask || (roleMask & applicant.possibleRoleMask) != roleMask)
        return RESULT_FAILED;

    if (applicant.isInGroup)
        return RESULT_FAILED;

    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        Listing* listing = findListingLocked(listingTicket);
        if (listing == nullptr)
            return RESULT_NOT_FOUND;

        if (listing->request.activityId != activityId)
            return RESULT_UNKNOWN_ACTIVITY;

        if (listing->leaderGuidLow == applicant.guidLow)
            return RESULT_FAILED;

        if (m_listingByLeader.find(applicant.guidLow) != m_listingByLeader.end())
            return RESULT_ALREADY_LISTED;

        if (applicant.level < listing->activity.minLevel)
            return RESULT_LEVEL_TOO_LOW;

        if (listing->request.itemLevel > 0.0f && applicant.itemLevel < listing->request.itemLevel)
            return RESULT_FAILED;

        if (listing->leaderTeam != applicant.team && !(listing->canGroupAcrossTeams && applicant.canGroupAcrossTeams))
            return RESULT_FAILED;

        if (getApplicationStatusLocked(*listing, applicant.guidLow) != APPLICATION_STATUS_NONE)
            return RESULT_FAILED;

        std::vector<uint32_t>& ownApplications = m_applicationsByPlayer[applicant.guidLow];
        if (ownApplications.size() >= MAX_APPLICATIONS_PER_PLAYER)
            return RESULT_TOO_MANY_APPLICATIONS;

        if (listing->applicationIds.size() >= MAX_APPLICANTS_PER_LISTING)
        {
            if (ownApplications.empty())
                m_applicationsByPlayer.erase(applicant.guidLow);

            return RESULT_GROUP_FULL;
        }

        const int64_t now = getNow();
        const uint32_t applicationId = m_nextTicketId++;

        ApplicantMember member;
        member.playerGuid = applicant.guid;
        member.virtualRealmAddress = applicant.virtualRealmAddress;
        member.level = applicant.level;
        member.itemLevel = applicant.itemLevel;
        member.classId = applicant.classId;
        member.possibleRoleMask = applicant.possibleRoleMask;
        member.selectedRoleMask = roleMask;

        Application application;
        application.listingId = listing->ticket.id;
        application.applicantGuidLow = applicant.guidLow;
        application.appliedTime = now;
        application.info.applicationTicket.requesterGuid = applicant.guid;
        application.info.applicationTicket.id = applicationId;
        application.info.applicationTicket.type = TICKET_TYPE_APPLICATION;
        application.info.applicationTicket.time = now;
        application.info.applicantPartyLeader = applicant.guid;
        application.info.applicationStatus = APPLICATION_STATUS_APPLIED;
        application.info.isNew = true;
        application.info.comment = comment;
        application.info.members.push_back(member);

        // a group that accepts everybody invites the applicant at once
        if (listing->request.autoAccept)
        {
            application.info.applicationStatus = APPLICATION_STATUS_INVITED;
            application.invitedRole = getFirstRole(roleMask);
            application.invitedTime = now;
        }

        notifyApplicantChangeLocked(application, *listing, notifications);
        application.info.isNew = false;

        outcome.applicationTicket = application.info.applicationTicket;
        outcome.listingTicket = listing->ticket;
        outcome.role = application.invitedRole;
        outcome.applicationStatus = application.info.applicationStatus;
        if (application.info.applicationStatus == APPLICATION_STATUS_INVITED)
            outcome.inviteExpireSeconds = getRemainingSeconds(application.invitedTime, INVITE_LIFETIME_SECONDS, now);

        ownApplications.push_back(applicationId);
        listing->applicationIds.push_back(applicationId);
        m_applications.emplace(applicationId, std::move(application));

        outcome.group = buildSearchResultLocked(*listing, applicant.guidLow, now);
    }

    sendNotifications(notifications);
    return RESULT_OK;
}

bool PremadeGroupMgr::cancelApplication(uint32_t applicantGuidLow, Ticket const& applicationTicket)
{
    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        const Application* application = findApplicationLocked(applicationTicket);
        if (application == nullptr || application->applicantGuidLow != applicantGuidLow)
            return false;

        endApplicationLocked(applicationTicket.id, APPLICATION_STATUS_CANCELLED, true, true, getNow(), notifications);
    }

    sendNotifications(notifications);
    return true;
}

bool PremadeGroupMgr::declineApplicant(uint32_t leaderGuidLow, Ticket const& listingTicket, Ticket const& applicationTicket)
{
    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        const Listing* listing = findListingLocked(listingTicket);
        if (listing == nullptr || listing->leaderGuidLow != leaderGuidLow)
            return false;

        const Application* application = findApplicationLocked(applicationTicket);
        if (application == nullptr || application->listingId != listing->ticket.id)
            return false;

        endApplicationLocked(applicationTicket.id, APPLICATION_STATUS_DECLINED, true, true, getNow(), notifications);
    }

    sendNotifications(notifications);
    return true;
}

bool PremadeGroupMgr::inviteApplicant(uint32_t leaderGuidLow, Ticket const& listingTicket, Ticket const& applicationTicket,
    std::vector<InvitedRole> const& roles)
{
    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        const Listing* listing = findListingLocked(listingTicket);
        if (listing == nullptr || listing->leaderGuidLow != leaderGuidLow)
            return false;

        Application* application = findApplicationLocked(applicationTicket);
        if (application == nullptr || application->listingId != listing->ticket.id)
            return false;

        if (application->info.applicationStatus != APPLICATION_STATUS_APPLIED || application->info.members.empty())
            return false;

        ApplicantMember const& applicant = application->info.members.front();

        // the role the leader chose for the applicant, his first own role when the leader chose none
        uint8_t role = 0;
        for (InvitedRole const& invitedRole : roles)
        {
            if (roles.size() == 1 || invitedRole.playerGuid == applicant.playerGuid)
            {
                role = invitedRole.role;
                break;
            }
        }

        if (role == 0)
            role = getFirstRole(applicant.selectedRoleMask);
        else if (!isSingleRole(role) || (applicant.selectedRoleMask & role) == 0)
            return false;

        const int64_t now = getNow();
        application->info.applicationStatus = APPLICATION_STATUS_INVITED;
        application->invitedRole = role;
        application->invitedTime = now;

        notifyApplicationStatusLocked(*application, *listing, now, notifications);
        notifyApplicantChangeLocked(*application, *listing, notifications);
    }

    sendNotifications(notifications);
    return true;
}

bool PremadeGroupMgr::beginInviteAnswer(uint32_t applicantGuidLow, Ticket const& applicationTicket, InviteAnswer& answer) const
{
    std::lock_guard<std::mutex> guard(m_mutex);

    const Application* application = findApplicationLocked(applicationTicket);
    if (application == nullptr || application->applicantGuidLow != applicantGuidLow)
        return false;

    if (application->info.applicationStatus != APPLICATION_STATUS_INVITED)
        return false;

    if (getNow() - application->invitedTime >= INVITE_LIFETIME_SECONDS)
        return false;

    const Listing* listing = findListingByIdLocked(application->listingId);
    if (listing == nullptr)
        return false;

    answer.leaderGuidLow = listing->leaderGuidLow;
    answer.maxPlayers = listing->activity.maxPlayers;
    answer.role = application->invitedRole;
    return true;
}

bool PremadeGroupMgr::finishInviteAnswer(uint32_t applicantGuidLow, Ticket const& applicationTicket, ApplicationStatus status)
{
    if (status != APPLICATION_STATUS_INVITE_ACCEPTED && status != APPLICATION_STATUS_INVITE_DECLINED && status != APPLICATION_STATUS_FAILED)
        return false;

    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        const Application* application = findApplicationLocked(applicationTicket);
        if (application == nullptr || application->applicantGuidLow != applicantGuidLow)
            return false;

        if (application->info.applicationStatus != APPLICATION_STATUS_INVITED)
            return false;

        endApplicationLocked(applicationTicket.id, status, true, true, getNow(), notifications);
    }

    sendNotifications(notifications);
    return true;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Hooks

void PremadeGroupMgr::onPlayerLogout(uint32_t guidLow)
{
    NotificationList notifications;
    {
        std::lock_guard<std::mutex> guard(m_mutex);
        const int64_t now = getNow();

        m_searchers.erase(guidLow);
        endApplicationsOfPlayerLocked(guidLow, 0, false, now, notifications);

        // a listed group needs a leader who answers the applicants: without him it leaves the list
        const auto listingItr = m_listingByLeader.find(guidLow);
        if (listingItr != m_listingByLeader.end())
            removeListingLocked(listingItr->second, STATUS_REASON_GROUP_GONE, APPLICATION_STATUS_DECLINED_DELISTED, false, now, notifications);
    }

    sendNotifications(notifications);
}

void PremadeGroupMgr::queueGroupEvent(GroupEvent const& groupEvent)
{
    std::lock_guard<std::mutex> guard(m_mutex);

    // without a listed group and without an application no change of a group matters
    if (m_listings.empty() && m_applications.empty())
        return;

    if (m_groupEvents.size() >= MAX_QUEUED_GROUP_EVENTS)
        return;

    m_groupEvents.push_back(groupEvent);
}

void PremadeGroupMgr::onGroupMemberAdded(uint32_t groupId, uint32_t leaderGuidLow, ListingMember const& member, uint32_t memberCount, bool isGroupFull)
{
    GroupEvent groupEvent;
    groupEvent.type = GroupEventType::MemberAdded;
    groupEvent.groupId = groupId;
    groupEvent.leaderGuidLow = leaderGuidLow;
    groupEvent.memberCount = memberCount;
    groupEvent.isGroupFull = isGroupFull;
    groupEvent.member = member;
    queueGroupEvent(groupEvent);
}

void PremadeGroupMgr::onGroupMemberRemoved(uint32_t groupId, uint32_t memberGuidLow)
{
    GroupEvent groupEvent;
    groupEvent.type = GroupEventType::MemberRemoved;
    groupEvent.groupId = groupId;
    groupEvent.member.guidLow = memberGuidLow;
    queueGroupEvent(groupEvent);
}

void PremadeGroupMgr::onGroupLeaderChanged(uint32_t groupId, uint32_t leaderGuidLow)
{
    GroupEvent groupEvent;
    groupEvent.type = GroupEventType::LeaderChanged;
    groupEvent.groupId = groupId;
    groupEvent.leaderGuidLow = leaderGuidLow;
    queueGroupEvent(groupEvent);
}

void PremadeGroupMgr::onGroupDisbanded(uint32_t groupId)
{
    GroupEvent groupEvent;
    groupEvent.type = GroupEventType::Disbanded;
    groupEvent.groupId = groupId;
    queueGroupEvent(groupEvent);
}

void PremadeGroupMgr::handleGroupEventLocked(GroupEvent const& groupEvent, int64_t now, NotificationList& notifications, std::vector<uint32_t>& newLeaders)
{
    switch (groupEvent.type)
    {
        case GroupEventType::MemberAdded:
        {
            const uint32_t memberGuidLow = groupEvent.member.guidLow;
            Listing* listing = findListingByGroupLocked(groupEvent.groupId);

            // a player who listed without a group: the group he now leads is the listed one,
            // as a plain member of another group he has nothing to list
            if (Listing* ownListing = findListingByLeaderLocked(memberGuidLow))
            {
                if (ownListing->groupId == 0)
                {
                    if (groupEvent.leaderGuidLow == memberGuidLow && listing == nullptr)
                    {
                        bindGroupLocked(*ownListing, groupEvent.groupId);
                        listing = ownListing;
                    }
                    else
                    {
                        removeListingLocked(ownListing->ticket.id, STATUS_REASON_GROUP_GONE, APPLICATION_STATUS_DECLINED_DELISTED, true, now, notifications);
                    }
                }
            }

            // the first member who joins a leader who listed alone
            if (listing == nullptr)
            {
                Listing* leaderListing = findListingByLeaderLocked(groupEvent.leaderGuidLow);
                if (leaderListing != nullptr && leaderListing->groupId == 0)
                {
                    bindGroupLocked(*leaderListing, groupEvent.groupId);
                    listing = leaderListing;
                }
            }

            // who is in a group applies nowhere else; the application to this group is ended by his answer to the invitation
            endApplicationsOfPlayerLocked(memberGuidLow, listing != nullptr ? listing->ticket.id : 0, true, now, notifications);

            if (listing == nullptr)
                return;

            const auto memberItr = std::find_if(listing->members.begin(), listing->members.end(), [memberGuidLow](ListingMember const& member)
            {
                return member.guidLow == memberGuidLow;
            });
            if (memberItr != listing->members.end())
                *memberItr = groupEvent.member;
            else
                listing->members.push_back(groupEvent.member);

            if (isListingFullLocked(*listing, std::max(groupEvent.memberCount, static_cast<uint32_t>(listing->members.size())), groupEvent.isGroupFull))
            {
                removeListingLocked(listing->ticket.id, STATUS_REASON_GROUP_FULL, APPLICATION_STATUS_DECLINED_FULL, true, now, notifications);
                return;
            }

            notifySearchersLocked(*listing, false, now, notifications);
            break;
        }
        case GroupEventType::MemberRemoved:
        {
            Listing* listing = findListingByGroupLocked(groupEvent.groupId);
            if (listing == nullptr)
                return;

            const uint32_t memberGuidLow = groupEvent.member.guidLow;
            std::erase_if(listing->members, [memberGuidLow](ListingMember const& member)
            {
                return member.guidLow == memberGuidLow;
            });

            // the group names its new leader or disbands with its next change
            if (listing->leaderGuidLow == memberGuidLow)
                listing->leaderGoneTime = now;

            notifySearchersLocked(*listing, false, now, notifications);
            break;
        }
        case GroupEventType::LeaderChanged:
        {
            Listing* listing = findListingByGroupLocked(groupEvent.groupId);
            if (listing == nullptr)
                return;

            const uint32_t newLeaderGuidLow = groupEvent.leaderGuidLow;
            if (listing->leaderGuidLow == newLeaderGuidLow)
            {
                listing->leaderGoneTime = 0;
                return;
            }

            // one listing per player: a new leader who has one already cannot take this one
            if (newLeaderGuidLow == 0 || m_listingByLeader.find(newLeaderGuidLow) != m_listingByLeader.end())
            {
                removeListingLocked(listing->ticket.id, STATUS_REASON_LEADER_CHANGED, APPLICATION_STATUS_DECLINED_DELISTED, true, now, notifications);
                return;
            }

            // the listing belongs to the group and follows its leader
            notifyListingStatusLocked(*listing, listing->leaderGuidLow, STATUS_REASON_LEADER_CHANGED, false, now, notifications);
            m_listingByLeader.erase(listing->leaderGuidLow);

            listing->leaderGuidLow = newLeaderGuidLow;
            listing->leaderGuid = makePlayerGuid(newLeaderGuidLow);
            listing->leaderGoneTime = 0;
            listing->touchedTime = now;
            for (ListingMember const& member : listing->members)
            {
                if (member.guidLow == newLeaderGuidLow)
                {
                    listing->leaderGuid = member.guid;
                    listing->leaderGuildId = member.guildId;
                    break;
                }
            }
            m_listingByLeader[newLeaderGuidLow] = listing->ticket.id;

            endApplicationsOfPlayerLocked(newLeaderGuidLow, 0, true, now, notifications);
            notifyListingStatusLocked(*listing, newLeaderGuidLow, STATUS_REASON_LEADER_CHANGED, true, now, notifications);

            // the new leader has seen none of the open applications
            if (!listing->applicationIds.empty())
            {
                Notification notification;
                notification.type = NotificationType::ApplicantList;
                notification.receiverGuidLow = newLeaderGuidLow;
                notification.listingTicket = listing->ticket;
                for (const uint32_t applicationId : listing->applicationIds)
                {
                    const auto applicationItr = m_applications.find(applicationId);
                    if (applicationItr == m_applications.end())
                        continue;

                    notification.applicants.push_back(applicationItr->second.info);
                    notification.applicants.back().isNew = true;
                }
                notifications.push_back(std::move(notification));
            }

            notifySearchersLocked(*listing, false, now, notifications);
            newLeaders.push_back(newLeaderGuidLow);
            break;
        }
        case GroupEventType::Disbanded:
        {
            if (const Listing* listing = findListingByGroupLocked(groupEvent.groupId))
                removeListingLocked(listing->ticket.id, STATUS_REASON_GROUP_GONE, APPLICATION_STATUS_DECLINED_DELISTED, true, now, notifications);
            break;
        }
    }
}

void PremadeGroupMgr::expireLocked(int64_t now, NotificationList& notifications)
{
    std::vector<uint32_t> expiredIds;

    for (auto const& [applicationId, application] : m_applications)
    {
        const bool isInvited = application.info.applicationStatus == APPLICATION_STATUS_INVITED;
        const int64_t startTime = isInvited ? application.invitedTime : application.appliedTime;
        const int64_t lifetime = isInvited ? INVITE_LIFETIME_SECONDS : APPLICATION_LIFETIME_SECONDS;
        if (now - startTime >= lifetime)
            expiredIds.push_back(applicationId);
    }

    for (const uint32_t applicationId : expiredIds)
        endApplicationLocked(applicationId, APPLICATION_STATUS_TIMEDOUT, true, true, now, notifications);

    expiredIds.clear();
    std::vector<uint32_t> leaderlessIds;
    for (auto const& [listingId, listing] : m_listings)
    {
        if (now - listing.touchedTime >= LISTING_LIFETIME_SECONDS)
            expiredIds.push_back(listingId);
        else if (listing.leaderGoneTime != 0 && now - listing.leaderGoneTime >= LEADER_GONE_GRACE_SECONDS)
            leaderlessIds.push_back(listingId);
    }

    for (const uint32_t listingId : expiredIds)
        removeListingLocked(listingId, STATUS_REASON_EXPIRED, APPLICATION_STATUS_DECLINED_DELISTED, true, now, notifications);

    for (const uint32_t listingId : leaderlessIds)
        removeListingLocked(listingId, STATUS_REASON_GROUP_GONE, APPLICATION_STATUS_DECLINED_DELISTED, false, now, notifications);

    std::erase_if(m_searchers, [now](auto const& searcher)
    {
        return now - searcher.second.time >= SEARCH_MEMORY_SECONDS;
    });
}

void PremadeGroupMgr::update(uint32_t diff)
{
    m_expiryTimer += diff;
    const bool isExpiryDue = m_expiryTimer >= EXPIRY_INTERVAL_MS;
    if (isExpiryDue)
        m_expiryTimer = 0;

    NotificationList notifications;
    std::vector<uint32_t> newLeaders;
    {
        std::lock_guard<std::mutex> guard(m_mutex);

        if (m_groupEvents.empty() && !isExpiryDue)
            return;

        std::vector<GroupEvent> groupEvents;
        groupEvents.swap(m_groupEvents);

        const int64_t now = getNow();
        for (GroupEvent const& groupEvent : groupEvents)
            handleGroupEventLocked(groupEvent, now, notifications, newLeaders);

        if (isExpiryDue)
            expireLocked(now, notifications);
    }

    // a listing whose new leader is gone or whose client has no group list leaves the list
    for (const uint32_t leaderGuidLow : newLeaders)
    {
        if (canLeadListing(leaderGuidLow))
            continue;

        std::lock_guard<std::mutex> guard(m_mutex);
        const auto listingItr = m_listingByLeader.find(leaderGuidLow);
        if (listingItr != m_listingByLeader.end())
            removeListingLocked(listingItr->second, STATUS_REASON_LEADER_CHANGED, APPLICATION_STATUS_DECLINED_DELISTED, true, getNow(), notifications);
    }

    sendNotifications(notifications);
}

//////////////////////////////////////////////////////////////////////////////////////////
// Sending, the mutex is not held

bool PremadeGroupMgr::canLeadListing(uint32_t guidLow)
{
    Player* player = sObjectMgr.getPlayer(guidLow);
    if (player == nullptr)
        return false;

    const WorldSession* session = player->getSession();
    if (session == nullptr)
        return false;

    return isSupported(session->getClientProtocol(), Feature::List);
}

void PremadeGroupMgr::sendNotifications(NotificationList& notifications)
{
    for (Notification& notification : notifications)
    {
        Player* receiver = sObjectMgr.getPlayer(notification.receiverGuidLow);
        if (receiver == nullptr)
            continue;

        WorldSession* session = receiver->getSession();
        if (session == nullptr)
            continue;

        const WoW::ClientProtocol protocol = session->getClientProtocol();
        switch (notification.type)
        {
            case NotificationType::ListingStatus:
            {
                if (!isSupported(protocol, Feature::List))
                    break;

                SmsgLfgListUpdateStatus managedPacket(notification.listingTicket, notification.request, notification.remainingSeconds,
                    notification.reason, notification.isListed);
                session->sendManagedPacket(managedPacket);
                break;
            }
            case NotificationType::ApplicantList:
            {
                if (!isSupported(protocol, Feature::Invite))
                    break;

                SmsgLfgListApplicantListUpdate managedPacket(notification.listingTicket, notification.applicants);
                session->sendManagedPacket(managedPacket);
                break;
            }
            case NotificationType::ApplicationStatus:
            {
                if (!isSupported(protocol, Feature::Apply))
                    break;

                SmsgLfgListApplicationStatusUpdate managedPacket(notification.applicationTicket, notification.listingTicket,
                    notification.inviteExpireSeconds, notification.result, notification.role, notification.applicationStatus);
                session->sendManagedPacket(managedPacket);
                break;
            }
            case NotificationType::SearchResultUpdate:
            {
                if (!isSupported(protocol, Feature::Search))
                    break;

                SmsgLfgListSearchResultUpdate managedPacket(notification.groups);
                session->sendManagedPacket(managedPacket);
                break;
            }
        }
    }

    notifications.clear();
}
