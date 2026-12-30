/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Management/LFG/PremadeGroupDefines.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace PremadeGroup
{
    /// How long a listed group stays in the list without a change of its leader
    inline constexpr int64_t LISTING_LIFETIME_SECONDS = 30 * 60;
    /// How long an application waits for the leader
    inline constexpr int64_t APPLICATION_LIFETIME_SECONDS = 5 * 60;
    /// How long an invited applicant may wait with his answer
    inline constexpr int64_t INVITE_LIFETIME_SECONDS = 90;
    /// How long the server remembers what a player searched to send him updates
    inline constexpr int64_t SEARCH_MEMORY_SECONDS = 2 * 60;
    /// Milliseconds between two expiry runs
    inline constexpr uint32_t EXPIRY_INTERVAL_MS = 1000;

    inline constexpr size_t MAX_LISTINGS_PER_PLAYER = 1;
    inline constexpr size_t MAX_APPLICATIONS_PER_PLAYER = 5;
    inline constexpr size_t MAX_APPLICANTS_PER_LISTING = 100;
    inline constexpr size_t MAX_SEARCH_RESULTS = 100;
    inline constexpr size_t MAX_REMEMBERED_SEARCHERS = 1000;
    inline constexpr size_t MAX_SEARCH_WORDS = 8;
    inline constexpr size_t MAX_SEARCH_ACTIVITIES = 64;
    inline constexpr size_t MAX_QUEUED_GROUP_EVENTS = 10000;

    /// Limits of the texts a client sends, in bytes
    inline constexpr size_t MAX_NAME_LENGTH = 127;
    inline constexpr size_t MAX_COMMENT_LENGTH = 1023;
    inline constexpr size_t MAX_VOICE_CHAT_LENGTH = 127;
    inline constexpr size_t MAX_SEARCH_TEXT_LENGTH = 255;

    /// The roles a member of a listed group can have (LfgRoles without the leader bit)
    inline constexpr uint8_t ROLE_MASK_TANK = 0x02;
    inline constexpr uint8_t ROLE_MASK_HEALER = 0x04;
    inline constexpr uint8_t ROLE_MASK_DAMAGE = 0x08;
    inline constexpr uint8_t ROLE_MASK_ALL = static_cast<uint8_t>(ROLE_MASK_TANK | ROLE_MASK_HEALER | ROLE_MASK_DAMAGE);

    /// Result of a request as the result messages of 7.x and 8.x clients carry it. 6 is the code of success,
    /// the other codes are the ones known for these clients. A failure without a known code of its own has
    /// the code of the general failure; several names share that number, so no switch over this enum.
    enum Result : uint8_t
    {
        RESULT_OK                   = 6,
        RESULT_FAILED               = 32,   // the general failure: no such listing, not allowed or bad data
        RESULT_UNKNOWN_ACTIVITY     = 38,   // the activity cannot be listed
        RESULT_NOT_LEADER           = 32,   // no code of its own known
        RESULT_ALREADY_LISTED       = 62,
        RESULT_TOO_MANY_APPLICATIONS = 32,  // no code of its own known
        RESULT_GROUP_FULL           = 30,
        RESULT_LEVEL_TOO_LOW        = 32,   // no code of its own known
        RESULT_NOT_FOUND            = 32
    };

    /// Why the status of a listing is sent, as 7.x and 8.x clients take it. The only code known for the state
    /// of a group is 6, listed or not; the listed flag of the message says which. An expired listing has its
    /// own code.
    enum StatusReason : uint8_t
    {
        STATUS_REASON_NONE          = 6,
        STATUS_REASON_LISTED        = 6,
        STATUS_REASON_CHANGED       = 6,
        STATUS_REASON_DELISTED      = 6,
        STATUS_REASON_EXPIRED       = 44,
        STATUS_REASON_GROUP_FULL    = 6,
        STATUS_REASON_GROUP_GONE    = 6,
        STATUS_REASON_LEADER_CHANGED = 6
    };

    /// State of a search as the search status message carries it. No value of this byte is known for any
    /// client: the message is not sent and these numbers are placeholders.
    enum SearchStatus : uint8_t
    {
        SEARCH_STATUS_DONE      = 0,
        SEARCH_STATUS_FAILED    = 1
    };

    /// What the server knows of an activity a group can be listed for
    struct ActivityInfo
    {
        uint32_t id = 0;
        uint32_t categoryId = 0;
        uint32_t groupId = 0;           // sub group of the category, 0: none
        uint32_t minLevel = 0;
        uint32_t maxPlayers = 0;        // 0: the size of the group type
        uint32_t filterFlags = 0;       // the filter bits of the category the activity answers to, 0: all
    };

    /// The activities of the client data of the server. It is filled once at start and only read afterwards.
    class ActivityStore
    {
    public:
        /// Fills the store from the client tables of the version the server runs. Returns the number of activities.
        size_t load();

        void addActivity(ActivityInfo const& activity);
        void clear();

        [[nodiscard]] bool isActivityKnown(uint32_t activityId) const;
        [[nodiscard]] std::optional<ActivityInfo> getActivity(uint32_t activityId) const;
        [[nodiscard]] size_t getActivityCount() const;

    private:
        std::unordered_map<uint32_t, ActivityInfo> m_activities;
    };

    /// What a handler copies from the player of its own session before it calls the manager
    struct PlayerSnapshot
    {
        uint32_t guidLow = 0;
        uint64_t guid = 0;
        uint32_t level = 0;
        uint8_t classId = 0;
        uint8_t possibleRoleMask = 0;
        float itemLevel = 0.0f;
        uint32_t guildId = 0;
        uint32_t team = 0;
        uint32_t virtualRealmAddress = 0;
        bool canGroupAcrossTeams = false;
        bool isInGroup = false;
    };

    /// One member of a listed group as the manager keeps it
    struct ListingMember
    {
        uint32_t guidLow = 0;
        uint64_t guid = 0;
        uint32_t guildId = 0;
        MemberInfo info;
    };

    /// The group of the player who lists, copied by the handler of that player
    struct GroupSnapshot
    {
        uint32_t groupId = 0;           // 0: the player has no group yet
        bool isLeader = true;
        bool isFull = false;
        std::vector<ListingMember> members;
    };

    /// A listed group for the player who asked for it
    struct ListingStatus
    {
        Ticket ticket;
        ListingRequest request;
        uint32_t remainingSeconds = 0;
    };

    /// A group a search found. The members are for the friend and guild lists the handler fills.
    struct FoundGroup
    {
        SearchResult result;
        std::vector<ListingMember> members;
        uint32_t leaderGuidLow = 0;
        uint32_t leaderGuildId = 0;
    };

    /// What the applicant is told after his application
    struct ApplyOutcome
    {
        Ticket applicationTicket;
        Ticket listingTicket;
        uint32_t inviteExpireSeconds = 0;
        uint8_t role = 0;
        uint8_t applicationStatus = APPLICATION_STATUS_NONE;
        SearchResult group;
    };

    /// What the handler needs to let an invited applicant join the group
    struct InviteAnswer
    {
        uint32_t leaderGuidLow = 0;
        uint32_t maxPlayers = 0;
        uint8_t role = 0;
    };
}

/// The list of groups that look for members ("premade groups"). The logic is the same for every client
/// version, the handlers ask PremadeGroup::isSupported for the client of their session.
///
/// Threads: every function may be called from any thread. The one mutex guards all data. While it is held
/// nothing is sent and no function of a player, a group or another manager is called: the data of a player
/// comes in as a copy made by the thread of that player, and what has to be sent is collected and sent
/// after the mutex is released.
class PremadeGroupMgr
{
private:
    PremadeGroupMgr() = default;
    ~PremadeGroupMgr() = default;

public:
    static PremadeGroupMgr& getInstance();
    void initialize();
    void finalize();

    PremadeGroupMgr(PremadeGroupMgr&&) = delete;
    PremadeGroupMgr(PremadeGroupMgr const&) = delete;
    PremadeGroupMgr& operator=(PremadeGroupMgr&&) = delete;
    PremadeGroupMgr& operator=(PremadeGroupMgr const&) = delete;

    /// Handles the queued changes of groups and, once per interval, what has expired
    void update(uint32_t diff);

    //////////////////////////////////////////////////////////////////////////////////////////
    // Activities
    [[nodiscard]] bool isActivityKnown(uint32_t activityId) const;
    [[nodiscard]] std::optional<PremadeGroup::ActivityInfo> getActivity(uint32_t activityId) const;
    [[nodiscard]] PremadeGroup::ActivityStore const& getActivityStore() const { return m_activityStore; }

    //////////////////////////////////////////////////////////////////////////////////////////
    // Requests of a player, called by the handler of his session

    /// Lists the group of the leader. The ticket is filled on success.
    PremadeGroup::Result listGroup(PremadeGroup::PlayerSnapshot const& leader, PremadeGroup::GroupSnapshot const& group,
        PremadeGroup::ListingRequest const& request, PremadeGroup::ListingStatus& status);

    /// Changes the listed group of the leader
    PremadeGroup::Result updateListing(PremadeGroup::PlayerSnapshot const& leader, PremadeGroup::Ticket const& ticket,
        PremadeGroup::ListingRequest const& request, PremadeGroup::ListingStatus& status);

    /// Takes the group of the leader from the list. The leader is told like everybody else, after the call.
    bool delistGroup(uint32_t leaderGuidLow, PremadeGroup::Ticket const& ticket);

    /// The listed group the player leads
    bool getListingStatus(uint32_t leaderGuidLow, PremadeGroup::ListingStatus& status) const;

    /// Finds the listed groups that fit the request and remembers the search for updates
    void search(PremadeGroup::PlayerSnapshot const& searcher, PremadeGroup::SearchRequest const& request,
        std::vector<PremadeGroup::FoundGroup>& groups, uint16_t& applicationsCount);

    PremadeGroup::Result applyToGroup(PremadeGroup::PlayerSnapshot const& applicant, PremadeGroup::Ticket const& listingTicket,
        uint32_t activityId, std::string const& comment, uint8_t roleMask, PremadeGroup::ApplyOutcome& outcome);

    bool cancelApplication(uint32_t applicantGuidLow, PremadeGroup::Ticket const& applicationTicket);

    bool declineApplicant(uint32_t leaderGuidLow, PremadeGroup::Ticket const& listingTicket, PremadeGroup::Ticket const& applicationTicket);

    bool inviteApplicant(uint32_t leaderGuidLow, PremadeGroup::Ticket const& listingTicket, PremadeGroup::Ticket const& applicationTicket,
        std::vector<PremadeGroup::InvitedRole> const& roles);

    /// Checks that the player is invited with this application and tells whom he joins. Nothing is changed.
    bool beginInviteAnswer(uint32_t applicantGuidLow, PremadeGroup::Ticket const& applicationTicket, PremadeGroup::InviteAnswer& answer) const;

    /// Ends the application of an invited player with the status the handler found
    /// (APPLICATION_STATUS_INVITE_ACCEPTED, APPLICATION_STATUS_INVITE_DECLINED or APPLICATION_STATUS_FAILED)
    bool finishInviteAnswer(uint32_t applicantGuidLow, PremadeGroup::Ticket const& applicationTicket, PremadeGroup::ApplicationStatus status);

    //////////////////////////////////////////////////////////////////////////////////////////
    // Hooks

    /// The player leaves the world: his listing, his applications and his search are removed.
    /// Not to be called while a lock of a group is held.
    void onPlayerLogout(uint32_t guidLow);

    // The hooks of a group only queue the change, the next update handles it. They may be called while the lock of the group is held.
    void onGroupMemberAdded(uint32_t groupId, uint32_t leaderGuidLow, PremadeGroup::ListingMember const& member, uint32_t memberCount, bool isGroupFull);
    void onGroupMemberRemoved(uint32_t groupId, uint32_t memberGuidLow);
    void onGroupLeaderChanged(uint32_t groupId, uint32_t leaderGuidLow);
    void onGroupDisbanded(uint32_t groupId);

    /// The guid a player with this low guid has in the list
    [[nodiscard]] static uint64_t makePlayerGuid(uint32_t guidLow);

private:
    struct Application
    {
        uint32_t listingId = 0;
        uint32_t applicantGuidLow = 0;
        PremadeGroup::ApplicantInfo info;       // ticket, status, comment and members as the leader sees them
        uint8_t invitedRole = 0;
        int64_t appliedTime = 0;
        int64_t invitedTime = 0;
    };

    struct Listing
    {
        PremadeGroup::Ticket ticket;
        uint32_t leaderGuidLow = 0;
        uint64_t leaderGuid = 0;
        uint32_t leaderGuildId = 0;
        uint32_t leaderTeam = 0;
        bool canGroupAcrossTeams = false;
        uint32_t virtualRealmAddress = 0;
        uint32_t groupId = 0;
        PremadeGroup::ListingRequest request;
        PremadeGroup::ActivityInfo activity;
        int64_t listedTime = 0;
        int64_t touchedTime = 0;
        int64_t leaderGoneTime = 0;             // when the leader left the group and no new one is known yet
        std::string searchableText;             // name and comment in lower case
        std::vector<PremadeGroup::ListingMember> members;
        std::vector<uint32_t> applicationIds;
    };

    struct Searcher
    {
        int64_t time = 0;
        std::unordered_set<uint32_t> listingIds;    // the groups his last search found
    };

    enum class GroupEventType : uint8_t
    {
        MemberAdded,
        MemberRemoved,
        LeaderChanged,
        Disbanded
    };

    struct GroupEvent
    {
        GroupEventType type = GroupEventType::MemberAdded;
        uint32_t groupId = 0;
        uint32_t leaderGuidLow = 0;
        uint32_t memberCount = 0;
        bool isGroupFull = false;
        PremadeGroup::ListingMember member;
    };

    enum class NotificationType : uint8_t
    {
        ListingStatus,
        ApplicantList,
        ApplicationStatus,
        SearchResultUpdate
    };

    /// One message for one player, built while the mutex is held and sent after it is released
    struct Notification
    {
        NotificationType type = NotificationType::ListingStatus;
        uint32_t receiverGuidLow = 0;
        PremadeGroup::Ticket listingTicket;
        PremadeGroup::Ticket applicationTicket;
        PremadeGroup::ListingRequest request;
        uint32_t remainingSeconds = 0;
        uint8_t reason = 0;
        bool isListed = false;
        std::vector<PremadeGroup::ApplicantInfo> applicants;
        uint32_t inviteExpireSeconds = 0;
        uint8_t result = 0;
        uint8_t role = 0;
        uint8_t applicationStatus = 0;
        std::vector<PremadeGroup::SearchResult> groups;
    };

    typedef std::vector<Notification> NotificationList;

    // Everything below "locked" expects the mutex to be held by the caller and sends nothing.
    [[nodiscard]] Listing* findListingLocked(PremadeGroup::Ticket const& ticket);
    [[nodiscard]] Listing* findListingByIdLocked(uint32_t listingId);
    [[nodiscard]] Listing const* findListingByIdLocked(uint32_t listingId) const;
    [[nodiscard]] Listing* findListingByLeaderLocked(uint32_t leaderGuidLow);
    [[nodiscard]] Listing const* findListingByLeaderLocked(uint32_t leaderGuidLow) const;
    [[nodiscard]] Listing* findListingByGroupLocked(uint32_t groupId);
    [[nodiscard]] Application* findApplicationLocked(PremadeGroup::Ticket const& ticket);
    [[nodiscard]] Application const* findApplicationLocked(PremadeGroup::Ticket const& ticket) const;
    [[nodiscard]] uint8_t getApplicationStatusLocked(Listing const& listing, uint32_t playerGuidLow) const;
    [[nodiscard]] PremadeGroup::SearchResult buildSearchResultLocked(Listing const& listing, uint32_t receiverGuidLow, int64_t now) const;
    [[nodiscard]] PremadeGroup::ListingStatus buildListingStatusLocked(Listing const& listing, int64_t now) const;
    [[nodiscard]] bool isListingFullLocked(Listing const& listing, uint32_t memberCount, bool isGroupFull) const;

    void notifySearchersLocked(Listing const& listing, bool isDelisted, int64_t now, NotificationList& notifications);
    void notifyApplicationStatusLocked(Application const& application, Listing const& listing, int64_t now, NotificationList& notifications) const;
    void notifyApplicantChangeLocked(Application const& application, Listing const& listing, NotificationList& notifications) const;
    void notifyListingStatusLocked(Listing const& listing, uint32_t receiverGuidLow, uint8_t reason, bool isListed, int64_t now, NotificationList& notifications) const;

    void endApplicationLocked(uint32_t applicationId, PremadeGroup::ApplicationStatus status, bool tellLeader, bool tellApplicant, int64_t now, NotificationList& notifications);
    void removeListingLocked(uint32_t listingId, uint8_t reason, PremadeGroup::ApplicationStatus applicationStatus, bool tellLeader, int64_t now, NotificationList& notifications);
    void endApplicationsOfPlayerLocked(uint32_t playerGuidLow, uint32_t keptListingId, bool tellApplicant, int64_t now, NotificationList& notifications);
    void bindGroupLocked(Listing& listing, uint32_t groupId);

    void handleGroupEventLocked(GroupEvent const& groupEvent, int64_t now, NotificationList& notifications, std::vector<uint32_t>& newLeaders);
    void expireLocked(int64_t now, NotificationList& notifications);
    void queueGroupEvent(GroupEvent const& groupEvent);

    // Sends what was collected. Never called while the mutex is held.
    static void sendNotifications(NotificationList& notifications);
    [[nodiscard]] static bool canLeadListing(uint32_t guidLow);

    PremadeGroup::ActivityStore m_activityStore;

    mutable std::mutex m_mutex;
    std::map<uint32_t, Listing> m_listings;                             // by ticket id
    std::unordered_map<uint32_t, uint32_t> m_listingByLeader;           // low guid of the leader -> ticket id
    std::unordered_map<uint32_t, uint32_t> m_listingByGroup;            // group id -> ticket id
    std::map<uint32_t, Application> m_applications;                     // by ticket id
    std::unordered_map<uint32_t, std::vector<uint32_t>> m_applicationsByPlayer;
    std::unordered_map<uint32_t, Searcher> m_searchers;                 // low guid of the player who searched
    std::vector<GroupEvent> m_groupEvents;
    uint32_t m_nextTicketId = 1;
    uint32_t m_expiryTimer = 0;     // only used by update()
};

#define sPremadeGroupMgr PremadeGroupMgr::getInstance()
