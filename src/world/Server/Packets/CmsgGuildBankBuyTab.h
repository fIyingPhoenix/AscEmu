/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgGuildBankBuyTab : public ManagedPacket
    {
    public:
        uint64_t guid;
        uint8_t tabId;

        CmsgGuildBankBuyTab() : CmsgGuildBankBuyTab(0, 0)
        {
        }

        CmsgGuildBankBuyTab(uint64_t guid, uint8_t tabId) :
            ManagedPacket(CMSG_GUILD_BANK_BUY_TAB, 9),
            guid(guid),
            tabId(tabId)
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
                return 2; // the tab and the byte holding the guid bits, only the non-zero guid bytes follow;
            return m_minimum_size;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion() || m_protocol.isBfA() || m_protocol.isShadowlands() || m_protocol.isDragonflight() || m_protocol.isTheWarWithinOrLater())
            {
                WoWGuid128 banker;
                packet >> banker;
                guid = WoWGuid::fromGuid128(banker).getRawGuid();
                packet >> tabId;
                return true;
            }

            if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                packet >> guid >> tabId;
                return true;
            }
            else if (m_protocol.isMop())
            {
                packet >> tabId;

                WoWGuid banker;
                banker[0] = packet.readBit();
                banker[1] = packet.readBit();
                banker[3] = packet.readBit();
                banker[7] = packet.readBit();
                banker[2] = packet.readBit();
                banker[6] = packet.readBit();
                banker[5] = packet.readBit();
                banker[4] = packet.readBit();

                packet.readByteSeq(banker[1]);
                packet.readByteSeq(banker[4]);
                packet.readByteSeq(banker[6]);
                packet.readByteSeq(banker[7]);
                packet.readByteSeq(banker[3]);
                packet.readByteSeq(banker[5]);
                packet.readByteSeq(banker[2]);
                packet.readByteSeq(banker[0]);

                guid = banker.getRawGuid();
                return true;
            }

            return false;
        }
    };
}
