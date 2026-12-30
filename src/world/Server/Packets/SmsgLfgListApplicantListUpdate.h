/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>
#include <utility>
#include <vector>

namespace AscEmu::Packets
{
    /// The applications to a listed group as its leader sees them: the ticket of the group, a result code, then
    /// every application with its members
    class SmsgLfgListApplicantListUpdate : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket listingTicket;
        std::vector<PremadeGroup::ApplicantInfo> applicants;
        uint32_t result = 6;                                            // the code of a listed group

        SmsgLfgListApplicantListUpdate() : SmsgLfgListApplicantListUpdate(PremadeGroup::Ticket{}, std::vector<PremadeGroup::ApplicantInfo>{})
        {
        }

        SmsgLfgListApplicantListUpdate(PremadeGroup::Ticket listingTicket, std::vector<PremadeGroup::ApplicantInfo> applicants) :
            ManagedPacket(SMSG_LFG_LIST_APPLICATION_UPDATE, 4 + 4),
            listingTicket(listingTicket),
            applicants(std::move(applicants))
        {
        }

    protected:
        size_t expectedSize() const override
        {
            size_t size = 40;
            for (const auto& applicant : applicants)
                size += 60 + applicant.comment.size() + applicant.members.size() * 44;
            return size;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasApplications(m_protocol))
                return false;

            PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, listingTicket);
            packet << static_cast<uint32_t>(applicants.size());
            packet << uint32_t(result);

            for (const auto& applicant : applicants)
            {
                const std::string comment = PremadeGroupWire::fitText(applicant.comment, 255);

                PremadeGroupWire::writeTicket(packet, m_protocol, m_receiverMapId, applicant.applicationTicket);
                packet << WoWGuid(applicant.applicantPartyLeader).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << static_cast<uint32_t>(applicant.members.size());
                for (const auto& member : applicant.members)
                {
                    packet << WoWGuid(member.playerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                    packet << uint32_t(member.virtualRealmAddress);
                    packet << float(member.itemLevel);
                    packet << uint32_t(member.level);
                    packet << uint32_t(member.honorLevel);
                    packet << uint8_t(member.possibleRoleMask);
                    packet << uint8_t(member.selectedRoleMask);
                    packet << uint32_t(0);                              // proving ground ranks, the server keeps none
                }

                packet.writeBits(static_cast<uint32_t>(applicant.applicationStatus), 4);
                packet.writeBit(applicant.listed ? 1 : 0);
                packet.writeBits(static_cast<uint32_t>(comment.size()), 8);
                packet.flushBits();
                packet.writeString(comment);
            }
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
