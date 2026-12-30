/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgGuildQuery : public ManagedPacket
    {
    public:
        uint32_t guildId = 0;

        uint64_t guildId64 = 0;
        uint64_t playerGuid = 0;

        CmsgGuildQuery() : CmsgGuildQuery(0, 0)
        {
        }

        CmsgGuildQuery(uint32_t guildId, uint64_t playerGuid) :
            ManagedPacket(CMSG_GUILD_QUERY, 16),
            guildId(guildId),
            playerGuid(playerGuid)
        {
        }

        bool deserialise(WorldPacket& packet) override
        {
            if (packet.remaining() < expectedSize())
                return false;

            return internalDeserialise(packet);
        }

    protected:
        size_t expectedSize() const override
        {
            if (m_protocol.isMop())
                return 2; // the two bytes holding the guid bits, only the non-zero guid bytes follow
            if (m_protocol.expansion <= WoW::Expansion::_WotLK)
                return 4;
            return m_minimum_size;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion() || m_protocol.isBfA() || m_protocol.isShadowlands() || m_protocol.isDragonflight() || m_protocol.isTheWarWithinOrLater())
            {
                WoWGuid128 guildGuid;
                packet >> guildGuid;
                WoWGuid128 clientPlayerGuid;
                packet >> clientPlayerGuid;
                guildId64 = WoWGuid::fromGuid128(guildGuid).getRawGuid();
                guildId = WoWGuid::fromGuid128(guildGuid).getLowGuid();
                playerGuid = WoWGuid::fromGuid128(clientPlayerGuid).getRawGuid();
                return true;
            }

            if (m_protocol.isMop())
            {
                WoWGuid guild;
                WoWGuid member;

                member[7] = packet.readBit();
                member[3] = packet.readBit();
                member[4] = packet.readBit();
                guild[3] = packet.readBit();
                guild[4] = packet.readBit();
                member[2] = packet.readBit();
                member[6] = packet.readBit();
                guild[2] = packet.readBit();
                guild[5] = packet.readBit();
                member[1] = packet.readBit();
                member[5] = packet.readBit();
                guild[7] = packet.readBit();
                member[0] = packet.readBit();
                guild[1] = packet.readBit();
                guild[6] = packet.readBit();
                guild[0] = packet.readBit();

                packet.readByteSeq(member[7]);
                packet.readByteSeq(guild[2]);
                packet.readByteSeq(guild[4]);
                packet.readByteSeq(guild[7]);
                packet.readByteSeq(member[6]);
                packet.readByteSeq(member[0]);
                packet.readByteSeq(guild[6]);
                packet.readByteSeq(guild[0]);
                packet.readByteSeq(guild[3]);
                packet.readByteSeq(member[2]);
                packet.readByteSeq(guild[5]);
                packet.readByteSeq(member[3]);
                packet.readByteSeq(guild[1]);
                packet.readByteSeq(member[4]);
                packet.readByteSeq(member[1]);
                packet.readByteSeq(member[5]);

                guildId64 = guild.getRawGuid();
                guildId = static_cast<uint32_t>(guildId64);
                playerGuid = member.getRawGuid();
                return true;
            }

            if (m_protocol.expansion <= WoW::Expansion::_WotLK)
            {
                packet >> guildId;
                return true;
            }
            else if (m_protocol.expansion > WoW::Expansion::_WotLK)
            {
                packet >> guildId64;
                guildId = static_cast<uint32_t>(guildId64);
                packet >> playerGuid;
                return true;
            }

            return false;
        }
    };
}
