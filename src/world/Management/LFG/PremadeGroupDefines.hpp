/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Server/ClientProtocol.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

/// Data of the premade group list, shared by the manager and the packets.
/// The packets fill and read these structs, each client version in its own layout.
namespace PremadeGroup
{
    /// The parts of the premade group list a client can be served
    enum class Feature : uint8_t
    {
        List,       // list, change and delist the own group
        Search,     // search the listed groups
        Apply,      // apply to a group and cancel the application
        Invite,     // invite or decline an applicant, answer an invitation
        Status      // status of the own group and the blacklist
    };

    /// Whether the layouts of a feature are known for this client. No client gets a message of a feature that is not supported.
    bool isSupported(WoW::ClientProtocol const& protocol, Feature feature);

    /// What a ticket stands for
    enum TicketType : uint32_t
    {
        TICKET_TYPE_LISTING     = 4,    // a listed group
        TICKET_TYPE_APPLICATION = 6     // an application to a listed group
    };

    /// Names a listed group or an application in every message
    struct Ticket
    {
        uint64_t requesterGuid = 0;     // the player who listed the group or applied
        uint32_t id = 0;
        uint32_t type = 0;              // TicketType
        int64_t time = 0;               // unix time of the listing or application

        bool operator==(Ticket const& other) const { return requesterGuid == other.requesterGuid && id == other.id && type == other.type; }
    };

    /// What the leader enters when he lists or changes his group
    struct ListingRequest
    {
        uint32_t activityId = 0;
        std::optional<uint32_t> questId;
        float itemLevel = 0.0f;         // required item level
        uint32_t honorLevel = 0;        // required honor level
        std::string name;
        std::string comment;
        std::string voiceChat;
        bool autoAccept = false;
        bool privateGroup = false;
    };

    /// One member of a listed group as a search result shows it
    struct MemberInfo
    {
        uint8_t classId = 0;
        uint8_t role = 0;               // LFG role mask of the member
        uint64_t guid = 0;              // the member, the Forever client is sent it; 0: not known
        uint8_t level = 0;              // level of the member, the Forever client is sent it
    };

    /// States of an application, as the clients name them
    enum ApplicationStatus : uint8_t
    {
        APPLICATION_STATUS_NONE             = 0,
        APPLICATION_STATUS_APPLIED          = 1,
        APPLICATION_STATUS_INVITED          = 2,
        APPLICATION_STATUS_FAILED           = 3,
        APPLICATION_STATUS_CANCELLED        = 4,
        APPLICATION_STATUS_DECLINED         = 5,
        APPLICATION_STATUS_DECLINED_FULL    = 6,
        APPLICATION_STATUS_DECLINED_DELISTED = 7,
        APPLICATION_STATUS_TIMEDOUT         = 8,
        APPLICATION_STATUS_INVITE_DECLINED  = 9,
        APPLICATION_STATUS_INVITE_ACCEPTED  = 10
    };

    /// A listed group as a search result or an update of one shows it
    struct SearchResult
    {
        Ticket listingTicket;
        uint32_t resultId = 0;                  // sequence of the result inside one answer
        uint64_t leaderGuid = 0;
        uint64_t lastTouchedAnyGuid = 0;        // the leader is sent where the client wants these
        uint32_t virtualRealmAddress = 0;
        uint32_t completedEncounters = 0;       // bit mask of the bosses the group has killed
        uint32_t age = 0;                       // seconds since the group was listed
        uint8_t applicationStatus = 0;          // ApplicationStatus of the receiver for this group
        ListingRequest request;
        std::vector<MemberInfo> members;
        std::vector<uint64_t> friendGuids;      // members who are friends of the receiver
        std::vector<uint64_t> guildMateGuids;   // members who are in the guild of the receiver
        bool isDelisted = false;                // only in an update: the group is gone
        uint64_t partyGuid = 0;                 // guid of the listed group, 7.3.5 and 8.x clients show it; 0: none
        uint32_t categoryId = 0;                // category of the listed activity, the Forever client is sent it
        uint32_t leaderAreaId = 0;              // zone the leader is in, the Forever client is sent it
    };

    /// What a player enters in the search
    struct SearchRequest
    {
        int32_t categoryId = 0;
        int32_t subActivityGroupId = 0;         // 0: every group of the category
        int32_t filter = 0;                     // filter bits of the category
        int32_t preferredFilters = 0;
        std::string searchText;                 // words the name or comment has to hold
        std::vector<uint32_t> activityIds;      // only these activities, empty: all of the category (clients that send the list)
        uint32_t languageFilter = 0;            // bit mask of the client languages a group may have, 7.x and 8.x clients send it
    };

    /// One member of an application (the applicant and the members of his party)
    struct ApplicantMember
    {
        uint64_t playerGuid = 0;
        uint32_t virtualRealmAddress = 0;
        uint32_t level = 0;
        uint32_t honorLevel = 0;
        float itemLevel = 0.0f;
        uint8_t classId = 0;
        uint8_t possibleRoleMask = 0;
        uint8_t selectedRoleMask = 0;
    };

    /// An application as the leader of the listed group sees it
    struct ApplicantInfo
    {
        Ticket applicationTicket;
        uint64_t applicantPartyLeader = 0;
        uint8_t applicationStatus = 0;          // ApplicationStatus
        bool isNew = false;                     // the leader has not been told of it before
        std::string comment;
        std::vector<ApplicantMember> members;
        bool listed = true;                     // the application is open; false once it is cancelled, declined or timed out
    };

    /// The role the leader gives one member of an application with the invitation
    struct InvitedRole
    {
        uint64_t playerGuid = 0;
        uint8_t role = 0;
    };

    /// An activity the receiver cannot list or search, with the reason
    struct BlacklistEntry
    {
        uint32_t activityId = 0;
        uint32_t reason = 0;
    };
}
