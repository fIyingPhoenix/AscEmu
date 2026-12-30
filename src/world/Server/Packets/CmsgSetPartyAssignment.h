/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    class CmsgSetPartyAssignment : public ManagedPacket
    {
    public:
        uint8_t assignment = 0;
        uint8_t partyIndex = 0;
        bool apply = false;
        WoWGuid guid;

        CmsgSetPartyAssignment() : ManagedPacket(CMSG_SET_PARTY_ASSIGNMENT, 2)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight))
            {
                // flags for the party index and for given or taken, assignment (four bytes from 11.x, one before), member, the index when flagged
                WoWGuid128 targetGuid;
                const bool hasPartyIndex = packet.readBit();
                apply = packet.readBit();
                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
                {
                    int32_t wideAssignment = 0;
                    packet >> wideAssignment;
                    assignment = wideAssignment == 0 ? uint8_t(0) : (wideAssignment == 1 ? uint8_t(1) : uint8_t(0xFF));
                }
                else
                {
                    packet >> assignment;
                }

                packet >> targetGuid;
                if (hasPartyIndex)
                    packet >> partyIndex;
                guid = WoWGuid::fromGuid128(targetGuid);
                return !packet.hadReadFailure();
            }

            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Shadowlands)))
            {
                // party index, assignment, member, and whether it is given or taken
                WoWGuid128 targetGuid;
                packet >> partyIndex >> assignment >> targetGuid;
                apply = packet.readBit();
                guid = WoWGuid::fromGuid128(targetGuid);
                return !packet.hadReadFailure();
            }

            if (!m_protocol.isMop())
                return false;

            packet >> assignment;
            packet >> partyIndex;

            guid[5] = packet.readBit();
            guid[6] = packet.readBit();
            guid[2] = packet.readBit();
            guid[3] = packet.readBit();
            guid[1] = packet.readBit();
            guid[0] = packet.readBit();
            guid[4] = packet.readBit();
            guid[7] = packet.readBit();

            apply = packet.readBit();

            packet.readByteSeq(guid[2]);
            packet.readByteSeq(guid[5]);
            packet.readByteSeq(guid[1]);
            packet.readByteSeq(guid[0]);
            packet.readByteSeq(guid[6]);
            packet.readByteSeq(guid[3]);
            packet.readByteSeq(guid[4]);
            packet.readByteSeq(guid[7]);

            return true;
        }
    };
}
