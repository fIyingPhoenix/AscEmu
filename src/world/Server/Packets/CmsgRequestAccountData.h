/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgRequestAccountData : public ManagedPacket
    {
    public:
        uint32_t accountDataId = 0;

        CmsgRequestAccountData() : CmsgRequestAccountData(0)
        {
        }

        CmsgRequestAccountData(uint32_t accountDataId) :
            ManagedPacket(CMSG_REQUEST_ACCOUNT_DATA, 4),
            accountDataId(accountDataId)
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
            if (m_protocol.expansion <= WoW::Expansion::_Cata)
                return m_minimum_size;
            else if (m_protocol.isMop())
                return 1; // 1 byte holding the 3 bit account data id
            return 0;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                packet >> accountDataId;
                return true;
            }
            else if (m_protocol.isMop())
            {
                accountDataId = static_cast<uint32_t>(packet.readBits(3));
                return true;
            }
            else if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
            {
                // the character the data belongs to, then the 3 bit account data id
                WoWGuid128 playerGuid;
                packet >> playerGuid;
                accountDataId = static_cast<uint32_t>(packet.readBits(3));
                return !packet.hadReadFailure();
            }
            else if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
            {
                // the character the data belongs to, then the id: 4 bits on 9.x, a 32 bit value from 10.x
                WoWGuid128 playerGuid;
                packet >> playerGuid;
                if (m_protocol.isShadowlands())
                {
                    accountDataId = static_cast<uint32_t>(packet.readBits(4));
                }
                else
                {
                    int32_t dataType = 0;
                    packet >> dataType;
                    if (dataType < 0)
                        return false;
                    accountDataId = static_cast<uint32_t>(dataType);
                }
                return !packet.hadReadFailure();
            }

            return false;
        }
    };
}
