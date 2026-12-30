/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    class CmsgGroupInvite : public ManagedPacket
    {
    public:
        std::string name;

        CmsgGroupInvite() : CmsgGroupInvite("")
        {
        }

        CmsgGroupInvite(std::string name) :
            ManagedPacket(CMSG_GROUP_INVITE, 1),
            name(name)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMidnight())
            {
                // a flag for the party index; the target: lengths of name and surname, realm, guid, name, surname; the index when
                // flagged. The 1.60 client always ends with one more byte, which is not used
                WoWGuid128 targetGuid;
                const bool hasPartyIndex = packet.readBit();
                packet.resetBitPos();
                const uint32_t nameLength = packet.readBits(6);
                const uint32_t surnameLength = packet.readBits(9);
                packet.readSkip<uint32_t>();
                packet >> targetGuid;
                name = packet.readString(nameLength);
                packet.readString(surnameLength);
                if (hasPartyIndex)
                    packet.readSkip<uint8_t>();
                if (m_protocol.isForever())
                    packet.readSkip<uint8_t>();
                return !packet.hadReadFailure();
            }

            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
            {
                // 9.x: the party index; 10.x and 11.x: a flag for it and the index at the end.
                // Between them the lengths of name and realm in 9 bits each, roles, target, name and realm
                WoWGuid128 targetGuid;
                bool hasPartyIndex = false;
                if (m_protocol.isShadowlands())
                    packet.readSkip<uint8_t>();
                else
                    hasPartyIndex = packet.readBit();

                packet.resetBitPos();
                const uint32_t nameLength = packet.readBits(9);
                const uint32_t realmLength = packet.readBits(9);
                packet.readSkip<uint32_t>();
                packet >> targetGuid;
                name = packet.readString(nameLength);
                packet.readString(realmLength);
                if (hasPartyIndex)
                    packet.readSkip<uint8_t>();
                return !packet.hadReadFailure();
            }

            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
            {
                // party index, roles, target; 6.x: the realm of the target; lengths of name and realm in 9 bits each
                WoWGuid128 targetGuid;
                packet.readSkip<uint8_t>();
                packet.readSkip<int32_t>();
                packet >> targetGuid;
                if (m_protocol.isWoD())
                    packet.readSkip<int32_t>();

                const uint32_t nameLength = packet.readBits(9);
                const uint32_t realmLength = packet.readBits(9);
                name = packet.readString(nameLength);
                packet.readString(realmLength);
                return !packet.hadReadFailure();
            }

            if (m_protocol.isMop())
            {
                WoWGuid unk_guid;

                packet.readSkip<uint32_t>();
                packet.readSkip<uint8_t>();
                packet.readSkip<uint32_t>();

                unk_guid[7] = packet.readBit();

                uint8_t realm_name_length = static_cast<uint8_t>(packet.readBits(9));

                unk_guid[3] = packet.readBit();

                uint8_t member_name_length = static_cast<uint8_t>(packet.readBits(9));

                unk_guid[2] = packet.readBit();
                unk_guid[5] = packet.readBit();
                unk_guid[4] = packet.readBit();
                unk_guid[0] = packet.readBit();
                unk_guid[1] = packet.readBit();
                unk_guid[6] = packet.readBit();

                packet.readByteSeq(unk_guid[7]);
                packet.readByteSeq(unk_guid[6]);
                packet.readByteSeq(unk_guid[0]);
                packet.readByteSeq(unk_guid[4]);

                std::string realm_name = packet.readString(realm_name_length);

                packet.readByteSeq(unk_guid[1]);
                packet.readByteSeq(unk_guid[2]);
                packet.readByteSeq(unk_guid[3]);

                name = packet.readString(member_name_length);

                packet.readByteSeq(unk_guid[5]);

                return true;
            }
            else if (m_protocol.isCata())
            {
                WoWGuid unk_guid;

                packet.readSkip<uint32_t>();
                packet.readSkip<uint32_t>();

                unk_guid[2] = packet.readBit();
                unk_guid[7] = packet.readBit();

                uint8_t realm_name_length = static_cast<uint8_t>(packet.readBits(9));

                unk_guid[3] = packet.readBit();

                uint8_t member_name_length = static_cast<uint8_t>(packet.readBits(10));

                unk_guid[5] = packet.readBit();
                unk_guid[4] = packet.readBit();
                unk_guid[6] = packet.readBit();
                unk_guid[0] = packet.readBit();
                unk_guid[1] = packet.readBit();

                packet.readByteSeq(unk_guid[4]);
                packet.readByteSeq(unk_guid[7]);
                packet.readByteSeq(unk_guid[6]);

                name = packet.readString(member_name_length);
                std::string realm_name = packet.readString(realm_name_length);

                packet.readByteSeq(unk_guid[1]);
                packet.readByteSeq(unk_guid[0]);
                packet.readByteSeq(unk_guid[5]);
                packet.readByteSeq(unk_guid[3]);
                packet.readByteSeq(unk_guid[2]);

                return true;
            }
            else if (m_protocol.expansion <= WoW::Expansion::_WotLK)
            {
                packet >> name;

                return true;
            }

            return false;
        }
    };
}
