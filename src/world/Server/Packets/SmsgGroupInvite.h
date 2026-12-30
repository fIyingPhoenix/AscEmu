/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Utilities/utf8String.hpp"
#include "Utilities/Util.hpp"

#include <cstdint>
#include <string>

namespace AscEmu::Packets
{
    class SmsgGroupInvite : public ManagedPacket
    {
        static const size_t PACKET_SIZE = sizeof(uint8_t) + 96;
    public:
        uint8_t failed;
        utf8_string name;
        WoWGuid inviterGuid;
        WoWGuid invitedGuid;
        std::string realmName;
        bool inGroup = false;

        SmsgGroupInvite() : SmsgGroupInvite(0, "", 0)
        {
        }

        SmsgGroupInvite(uint8_t failed, std::string name, uint64_t inviterGuid, uint64_t invitedGuid = 0, std::string realmName = "", bool inGroup = false) :
            ManagedPacket(SMSG_GROUP_INVITE, PACKET_SIZE),
            failed(failed),
            name(name),
            inviterGuid(inviterGuid),
            invitedGuid(invitedGuid),
            realmName(realmName),
            inGroup(inGroup)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
                return internalSerialiseFromShadowlands(packet);

            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // 6.x to 8.x: five flags and the length of the name of the inviter; the realm, the guids and the roles
                // follow in an order that differs between the two
                std::string normalizedRealm;
                for (const char c : realmName)
                {
                    if (c != ' ' && c != '\'')
                        normalizedRealm += c;
                }

                const std::string inviterName = name.c_str();
                const auto nameLength = static_cast<uint32_t>(inviterName.size() > 63 ? 63 : inviterName.size());
                const auto realmLength = static_cast<uint32_t>(realmName.size() > 255 ? 255 : realmName.size());
                const auto normalizedLength = static_cast<uint32_t>(normalizedRealm.size() > 255 ? 255 : normalizedRealm.size());

                packet.writeBit(!inGroup);                              // can accept
                packet.writeBit(false);                                 // may move the player to another realm
                packet.writeBit(false);
                packet.writeBit(false);
                packet.writeBit(false);
                packet.writeBits(nameLength, 6);
                packet.flushBits();

                if (m_protocol.isWoD())
                {
                    packet << inviterGuid.toGuid128(m_protocol.realmId, m_receiverMapId);
                    packet << WoWGuid128();                             // account of the inviter
                    packet << m_protocol.getVirtualRealmAddress();
                    packet << int16_t(0);
                }
                else
                {
                    packet << m_protocol.getVirtualRealmAddress();
                }

                packet.writeBit(true);                                  // realm of this server
                packet.writeBit(false);
                packet.writeBits(realmLength, 8);
                packet.writeBits(normalizedLength, 8);
                packet.flushBits();
                packet.append(reinterpret_cast<const uint8_t*>(realmName.data()), realmLength);
                packet.append(reinterpret_cast<const uint8_t*>(normalizedRealm.data()), normalizedLength);

                if (!m_protocol.isWoD())
                {
                    packet << inviterGuid.toGuid128(m_protocol.realmId, m_receiverMapId);
                    packet << WoWGuid128();                             // account of the inviter
                    packet << uint16_t(0);
                }

                packet << uint32_t(0);                                  // proposed roles
                packet << uint32_t(0);                                  // dungeon slots
                packet << uint32_t(0);                                  // completed dungeons
                packet.append(reinterpret_cast<const uint8_t*>(inviterName.data()), nameLength);
                return true;
            }

            if (m_protocol.isMop())
            {
                packet.writeBits(static_cast<uint32_t>(realmName.size()), 8);
                packet.writeBits(0, 8);
                packet.writeBit(invitedGuid[2]);
                packet.writeBit(0);
                packet.writeBits(static_cast<uint32_t>(name.size()), 6);
                packet.writeBit(invitedGuid[7]);
                packet.writeBit(invitedGuid[5]);
                packet.writeBit(!inGroup);
                packet.writeBit(0);
                packet.writeBit(invitedGuid[1]);
                packet.writeBit(1);
                packet.writeBit(1);
                packet.writeBits(0, 22);
                packet.writeBit(invitedGuid[3]);
                packet.writeBit(invitedGuid[0]);
                packet.writeBit(invitedGuid[4]);
                packet.writeBit(invitedGuid[6]);
                packet.flushBits();

                packet.writeByteSeq(invitedGuid[6]);
                packet.writeString(realmName);
                packet.writeByteSeq(invitedGuid[7]);
                packet.writeByteSeq(invitedGuid[2]);
                packet.writeByteSeq(invitedGuid[0]);
                packet << uint64_t(0);
                packet << uint32_t(0);
                packet << uint32_t(0);
                packet.writeByteSeq(invitedGuid[1]);
                packet.writeByteSeq(invitedGuid[5]);
                packet.writeByteSeq(invitedGuid[4]);
                packet << int32_t(0);
                packet.writeString(name);
                packet.writeByteSeq(invitedGuid[3]);
                packet << uint32_t(0);

                return true;
            }
            else if (m_protocol.isCata())
            {
                packet.writeBit(0);

                packet.writeBit(inviterGuid[0]);
                packet.writeBit(inviterGuid[3]);
                packet.writeBit(inviterGuid[2]);

                packet.writeBit(failed);                   //not in group

                packet.writeBit(inviterGuid[6]);
                packet.writeBit(inviterGuid[5]);

                packet.writeBits(0, 9);

                packet.writeBit(inviterGuid[4]);

                packet.writeBits(strlen(name.c_str()), 7);

                packet.writeBits(0, 24);
                packet.writeBit(0);

                packet.writeBit(inviterGuid[1]);
                packet.writeBit(inviterGuid[7]);

                packet.flushBits();

                packet.writeByteSeq(inviterGuid[1]);
                packet.writeByteSeq(inviterGuid[4]);

                packet << int32_t(::Util::getMSTime());
                packet << int32_t(0);
                packet << int32_t(0);

                packet.writeByteSeq(inviterGuid[6]);
                packet.writeByteSeq(inviterGuid[0]);
                packet.writeByteSeq(inviterGuid[2]);
                packet.writeByteSeq(inviterGuid[3]);
                packet.writeByteSeq(inviterGuid[5]);
                packet.writeByteSeq(inviterGuid[7]);

                packet.writeString(name);

                packet << int32_t(0);

                return true;
            }
            else if (m_protocol.expansion < WoW::Expansion::_Cata)
            {
                packet << failed << name;

                return true;
            }

            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return true; }

    private:
        /// 9.x and later: six flags and the length of the name, the realm as one block, and the roles in one byte from 10.x.
        /// 11.x adds a flag after the length of the name; 12.x a surname and a further flag, and moves the realm behind the guids.
        bool internalSerialiseFromShadowlands(WorldPacket& packet)
        {
            const bool fromDragonflight = m_protocol.isMainlineAtLeast(WoW::Expansion::_Dragonflight);
            const bool fromWarWithin = m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin);
            const bool midnight = m_protocol.isMidnight();

            std::string normalizedRealm;
            for (const char c : realmName)
            {
                if (c != ' ' && c != '\'')
                    normalizedRealm += c;
            }

            const std::string inviterName = name.c_str();
            const auto nameLength = static_cast<uint32_t>(inviterName.size() > 63 ? 63 : inviterName.size());
            const auto realmLength = static_cast<uint32_t>(realmName.size() > 255 ? 255 : realmName.size());
            const auto normalizedLength = static_cast<uint32_t>(normalizedRealm.size() > 255 ? 255 : normalizedRealm.size());

            const auto writeRealm = [&]()
            {
                packet << m_protocol.getVirtualRealmAddress();
                packet.writeBit(true);                                  // realm of this server
                packet.writeBit(false);
                packet.writeBits(realmLength, 8);
                packet.writeBits(normalizedLength, 8);
                packet.flushBits();
                packet.append(reinterpret_cast<const uint8_t*>(realmName.data()), realmLength);
                packet.append(reinterpret_cast<const uint8_t*>(normalizedRealm.data()), normalizedLength);
            };

            packet.writeBit(!inGroup);                                  // can accept
            packet.writeBit(false);
            packet.writeBit(false);
            packet.writeBit(false);
            packet.writeBit(false);                                     // several roles allowed
            packet.writeBit(false);                                     // quest session
            packet.writeBits(nameLength, 6);
            if (midnight)
                packet.writeBits(0, 9);                                 // surname
            if (fromWarWithin)
                packet.writeBit(false);                                 // inviter of the other faction
            if (midnight)
                packet.writeBit(false);
            packet.flushBits();

            if (!midnight)
                writeRealm();

            packet << inviterGuid.toGuid128(m_protocol.realmId, m_receiverMapId);
            packet << WoWGuid128();                                     // account of the inviter
            packet << uint16_t(0);

            if (midnight)
                writeRealm();

            if (fromDragonflight)
                packet << uint8_t(0);                                   // proposed roles
            else
                packet << uint32_t(0);

            packet << uint32_t(0);                                      // dungeon slots
            packet << uint32_t(0);                                      // completed dungeons
            packet.append(reinterpret_cast<const uint8_t*>(inviterName.data()), nameLength);
            return true;
        }
    };
}
