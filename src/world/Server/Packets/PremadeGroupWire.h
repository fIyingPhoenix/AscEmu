/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Management/LFG/PremadeGroupDefines.hpp"
#include "Network/WorldPacket.hpp"
#include "Server/ClientProtocol.hpp"
#include "WoWGuid.hpp"

#include <cstddef>
#include <cstdint>
#include <ctime>
#include <string>

/// The parts of the premade group list messages that several messages share, each client version in its own layout.
namespace AscEmu::Packets::PremadeGroupWire
{
    /// Clients whose ticket layout is known: 6.x to 12.x and the Forever client, which has the ticket of 9.x
    inline bool hasTicket(WoW::ClientProtocol const& protocol)
    {
        return protocol.isMainlineAtLeast(WoW::Expansion::_WoD);
    }

    /// Clients whose listing request layout is known: 6.x, 7.x and 8.x
    inline bool hasListingRequest(WoW::ClientProtocol const& protocol)
    {
        return protocol.isWoD() || protocol.isLegion() || protocol.isBfA();
    }

    /// Clients of 7.x and 8.x: they share the layouts of the application messages
    inline bool hasApplications(WoW::ClientProtocol const& protocol)
    {
        return protocol.isLegion() || protocol.isBfA();
    }

    /// Unix time a number of seconds from now, 0 stays 0. 7.x and 8.x clients take end times, not durations.
    inline uint32_t secondsFromNow(uint32_t seconds)
    {
        if (seconds == 0)
            return 0;

        return static_cast<uint32_t>(std::time(nullptr)) + seconds;
    }

    /// A text cut to the length its bit field can hold
    inline std::string fitText(std::string const& text, size_t maxLength)
    {
        return text.size() > maxLength ? text.substr(0, maxLength) : text;
    }

    /// Ticket: requester, id, type, time. 9.x and later have a 64 bit time and close with one bit.
    inline void writeTicket(WorldPacket& packet, WoW::ClientProtocol const& protocol, uint32_t receiverMapId, PremadeGroup::Ticket const& ticket)
    {
        packet << WoWGuid(ticket.requesterGuid).toGuid128(protocol.realmId, receiverMapId);
        packet << uint32_t(ticket.id);
        packet << uint32_t(ticket.type);
        if (protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
        {
            packet << int64_t(ticket.time);
            packet.writeBit(0);                                         // meaning unknown
            packet.flushBits();
        }
        else
        {
            packet << static_cast<uint32_t>(ticket.time);
        }
    }

    inline void readTicket(WorldPacket& packet, WoW::ClientProtocol const& protocol, PremadeGroup::Ticket& ticket)
    {
        WoWGuid128 requester;
        packet >> requester >> ticket.id >> ticket.type;
        ticket.requesterGuid = WoWGuid::fromGuid128(requester).getRawGuid();
        if (protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
        {
            packet >> ticket.time;
            packet.resetBitPos();
            packet.readBit();
            packet.resetBitPos();
        }
        else
        {
            uint32_t time = 0;
            packet >> time;
            ticket.time = time;
        }
    }

    /// Listing request: activity and required item level, 7.x and 8.x the honor level; the lengths of the three
    /// texts and the flags as bits; the texts; 7.x and 8.x the quest when the group is listed for one.
    /// Only for clients of hasListingRequest().
    inline void writeListingRequest(WorldPacket& packet, WoW::ClientProtocol const& protocol, PremadeGroup::ListingRequest const& request)
    {
        const std::string name = fitText(request.name, 255);
        const std::string comment = fitText(request.comment, 2047);
        const std::string voiceChat = fitText(request.voiceChat, 255);
        const bool hasQuest = !protocol.isWoD() && request.questId.has_value() && *request.questId != 0;

        packet << uint32_t(request.activityId);
        packet << float(request.itemLevel);
        if (!protocol.isWoD())
            packet << uint32_t(request.honorLevel);

        packet.writeBits(static_cast<uint32_t>(name.size()), 8);
        packet.writeBits(static_cast<uint32_t>(comment.size()), 11);
        packet.writeBits(static_cast<uint32_t>(voiceChat.size()), 8);
        packet.writeBit(request.autoAccept ? 1 : 0);
        if (!protocol.isWoD())
        {
            packet.writeBit(request.privateGroup ? 1 : 0);
            packet.writeBit(hasQuest ? 1 : 0);
        }
        packet.flushBits();

        packet.writeString(name);
        packet.writeString(comment);
        packet.writeString(voiceChat);

        if (hasQuest)
            packet << uint32_t(*request.questId);
    }

    /// Reads a listing request, false when the client has no known layout or the data ends early
    inline bool readListingRequest(WorldPacket& packet, WoW::ClientProtocol const& protocol, PremadeGroup::ListingRequest& request)
    {
        if (!hasListingRequest(protocol))
            return false;

        packet >> request.activityId >> request.itemLevel;
        if (!protocol.isWoD())
            packet >> request.honorLevel;

        packet.resetBitPos();
        const uint32_t nameLength = packet.readBits(8);
        const uint32_t commentLength = packet.readBits(11);
        const uint32_t voiceChatLength = packet.readBits(8);
        request.autoAccept = packet.readBit();
        bool hasQuest = false;
        if (!protocol.isWoD())
        {
            request.privateGroup = packet.readBit();
            hasQuest = packet.readBit();
        }
        packet.resetBitPos();

        if (packet.hadReadFailure())
            return false;

        request.name = packet.readString(nameLength);
        request.comment = packet.readString(commentLength);
        request.voiceChat = packet.readString(voiceChatLength);

        request.questId.reset();
        if (hasQuest)
        {
            uint32_t questId = 0;
            packet >> questId;
            request.questId = questId;
        }

        return !packet.hadReadFailure();
    }

    /// One listed group. Only for clients of hasListingRequest().
    inline void writeSearchResult(WorldPacket& packet, WoW::ClientProtocol const& protocol, uint32_t receiverMapId, PremadeGroup::SearchResult const& result)
    {
        const WoWGuid128 leader = WoWGuid(result.leaderGuid).toGuid128(protocol.realmId, receiverMapId);
        const WoWGuid128 lastTouched = WoWGuid(result.lastTouchedAnyGuid != 0 ? result.lastTouchedAnyGuid : result.leaderGuid).toGuid128(protocol.realmId, receiverMapId);

        if (protocol.isWoD())
        {
            // 6.x: ticket and request first, four guids, counts, the age in seconds, then the members
            writeTicket(packet, protocol, receiverMapId, result.listingTicket);
            writeListingRequest(packet, protocol, result.request);
            packet << leader;
            packet << lastTouched;
            packet << lastTouched;
            packet << lastTouched;
            packet << uint32_t(0);                                      // meaning unknown
            packet << uint32_t(0);                                      // count of a guid list, never filled
            packet << uint32_t(0);                                      // count of a guid list, never filled
            packet << uint32_t(0);                                      // count of friends, never filled
            packet << static_cast<uint32_t>(result.members.size());
            packet << uint32_t(0);                                      // meaning unknown
            packet << uint32_t(result.age);
            packet << uint8_t(0);                                       // meaning unknown
            for (const auto& member : result.members)
                packet << uint8_t(member.classId) << uint8_t(member.role);
            return;
        }

        // 7.x and 8.x: ticket, sequence, the leader and who touched the listing, its name, comment and voice chat
        // last; realm; counts of battle.net friends, friends, guild mates and members; encounters, time of the
        // listing, own application status, the group; the three guid lists, the members, the request.
        writeTicket(packet, protocol, receiverMapId, result.listingTicket);
        packet << uint32_t(result.resultId);
        packet << leader;
        packet << lastTouched;
        packet << lastTouched;
        packet << lastTouched;
        packet << lastTouched;
        packet << uint32_t(result.virtualRealmAddress);
        packet << uint32_t(0);                                          // battle.net friends, the server knows none
        packet << static_cast<uint32_t>(result.friendGuids.size());
        packet << static_cast<uint32_t>(result.guildMateGuids.size());
        packet << static_cast<uint32_t>(result.members.size());
        packet << uint32_t(result.completedEncounters);
        packet << uint32_t(static_cast<uint32_t>(std::time(nullptr)) - result.age);
        packet << uint8_t(result.applicationStatus);
        packet << WoWGuid(result.partyGuid).toGuid128(protocol.realmId, receiverMapId);

        for (const uint64_t friendGuid : result.friendGuids)
            packet << WoWGuid(friendGuid).toGuid128(protocol.realmId, receiverMapId);

        for (const uint64_t guildMateGuid : result.guildMateGuids)
            packet << WoWGuid(guildMateGuid).toGuid128(protocol.realmId, receiverMapId);

        for (const auto& member : result.members)
            packet << uint8_t(member.classId) << uint8_t(member.role);

        writeListingRequest(packet, protocol, result.request);
    }

    /// Upper bound of the bytes one listed group takes
    inline size_t searchResultSize(PremadeGroup::SearchResult const& result)
    {
        return 200 + result.request.name.size() + result.request.comment.size() + result.request.voiceChat.size()
            + result.members.size() * 2 + (result.friendGuids.size() + result.guildMateGuids.size()) * 18;
    }

    /// Bytes between the counts and the members of one group in an update of the Forever client
    inline constexpr size_t FOREVER_UPDATE_BLOCK_SIZE = 29;

    /// Bytes that follow the role mask of a member of the Forever client, the guid of its account left out
    inline constexpr size_t FOREVER_MEMBER_BLOCK_SIZE = 41;

    /// A number of bytes that are 0
    inline void writeZeroBytes(WorldPacket& packet, size_t count)
    {
        for (size_t i = 0; i < count; ++i)
            packet << uint8_t(0);
    }

    /// Listing request of the Forever client: 48 bits with the count of activities in the first 5 and the
    /// length of the comment in 11 bits from the 16th on; the category; 16 bytes and a 16 bit value; the
    /// activities; the comment. A group is listed for one activity here, the name and the voice chat are not
    /// sent.
    inline void writeForeverListingRequest(WorldPacket& packet, PremadeGroup::ListingRequest const& request, uint32_t categoryId)
    {
        const std::string comment = fitText(request.comment, 2047);
        const uint32_t activityCount = request.activityId != 0 ? 1 : 0;

        packet.writeBits(activityCount, 5);
        packet.writeBits(uint32_t(0), 10);                              // meaning unknown
        packet.writeBits(static_cast<uint32_t>(comment.size()), 11);
        packet.writeBits(uint32_t(0), 22);                              // meaning unknown
        packet.flushBits();

        packet << uint32_t(categoryId);
        writeZeroBytes(packet, 16);                                     // meaning unknown
        packet << uint16_t(0);                                          // meaning unknown

        if (activityCount != 0)
            packet << uint32_t(request.activityId);

        packet.writeString(comment);
    }

    /// The value the Forever client is sent with the class of a member, 0 for a class without a known value
    inline uint32_t getForeverClassValue(uint8_t classId)
    {
        switch (classId)
        {
            case 1:     return 1491;
            case 2:     return 1486;
            case 3:     return 1485;
            case 4:     return 1488;
            case 5:     return 1487;
            case 7:     return 1489;
            case 8:     return 1482;
            case 9:     return 1490;
            case 11:    return 1484;
            default:    return 0;
        }
    }

    /// The single role of a member of the Forever client from his role mask: 0 tank, 1 healer, 2 damage
    inline uint8_t getForeverRole(uint8_t roleMask)
    {
        if ((roleMask & 0x02) != 0)
            return 0;

        if ((roleMask & 0x04) != 0)
            return 1;

        return 2;
    }

    /// The members of a listed group for the Forever client: guid, level, class, single role, a value of the
    /// class, role mask, the guid of the account, 41 bytes and one bit that marks the leader. A group of one
    /// member whose guid is not known is the leader alone.
    inline void writeForeverMembers(WorldPacket& packet, WoW::ClientProtocol const& protocol, uint32_t receiverMapId, PremadeGroup::SearchResult const& result)
    {
        for (const auto& member : result.members)
        {
            const uint64_t memberGuid = (member.guid == 0 && result.members.size() == 1) ? result.leaderGuid : member.guid;

            packet << WoWGuid(memberGuid).toGuid128(protocol.realmId, receiverMapId);
            packet << uint8_t(member.level);
            packet << uint8_t(member.classId);
            packet << uint8_t(getForeverRole(member.role));
            packet << uint32_t(getForeverClassValue(member.classId));
            packet << uint8_t(member.role);
            packet << WoWGuid128();                                     // account of the member, the server knows none
            writeZeroBytes(packet, FOREVER_MEMBER_BLOCK_SIZE);          // meaning unknown
            packet.writeBit(memberGuid != 0 && memberGuid == result.leaderGuid ? 1 : 0);
            packet.flushBits();
        }
    }

    /// One listed group for the Forever client: ticket, sequence, the request, the leader and who touched the
    /// listing, its name, comment and voice chat last; realm and zone of the leader; five counts with the
    /// members as the last; the time of the listing; the group; the members.
    inline void writeForeverSearchResult(WorldPacket& packet, WoW::ClientProtocol const& protocol, uint32_t receiverMapId, PremadeGroup::SearchResult const& result)
    {
        const WoWGuid128 leader = WoWGuid(result.leaderGuid).toGuid128(protocol.realmId, receiverMapId);
        const WoWGuid128 lastTouched = WoWGuid(result.lastTouchedAnyGuid != 0 ? result.lastTouchedAnyGuid : result.leaderGuid).toGuid128(protocol.realmId, receiverMapId);
        const int64_t now = static_cast<int64_t>(std::time(nullptr));

        writeTicket(packet, protocol, receiverMapId, result.listingTicket);
        packet << uint32_t(result.resultId);
        writeForeverListingRequest(packet, result.request, result.categoryId);
        packet << uint8_t(5);                                           // the same in every group, meaning unknown
        packet << leader;
        packet << lastTouched;
        packet << lastTouched;
        packet << lastTouched;
        packet << lastTouched;
        packet << uint32_t(result.virtualRealmAddress);
        packet << uint32_t(result.leaderAreaId);
        packet << uint32_t(0);                                          // meaning unknown
        packet << uint32_t(0);                                          // meaning unknown
        packet << uint32_t(0);                                          // meaning unknown
        packet << uint32_t(0);                                          // meaning unknown
        packet << static_cast<uint32_t>(result.members.size());
        packet << uint32_t(0);                                          // meaning unknown
        packet << int64_t(now - static_cast<int64_t>(result.age));
        packet << uint8_t(0);                                           // meaning unknown
        packet << WoWGuid(result.partyGuid).toGuid128(protocol.realmId, receiverMapId);

        // 21 bytes, then the numbers 1 to 8 with four bytes after each but the last, then 5 and one byte: the
        // same in every group, meaning unknown
        writeZeroBytes(packet, 21);
        for (uint8_t i = 1; i <= 8; ++i)
        {
            packet << uint8_t(i);
            if (i != 8)
                packet << uint32_t(0);
        }
        packet << uint8_t(5);
        packet << uint8_t(0);

        writeForeverMembers(packet, protocol, receiverMapId, result);

        packet.writeBit(0);                                             // meaning unknown
        packet.flushBits();
    }

    /// Upper bound of the bytes one listed group takes for the Forever client
    inline size_t foreverSearchResultSize(PremadeGroup::SearchResult const& result)
    {
        return 300 + result.request.comment.size() + result.members.size() * 72;
    }
}
