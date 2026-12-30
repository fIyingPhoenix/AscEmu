/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// Tells the client whether the black market of the keeper is open.
    class SmsgBlackMarketOpenResult : public ManagedPacket
    {
    public:
        uint64_t guid;
        bool open;

        SmsgBlackMarketOpenResult() : SmsgBlackMarketOpenResult(0, false)
        {
        }

        SmsgBlackMarketOpenResult(uint64_t guid, bool open) :
            ManagedPacket(SMSG_BLACK_MARKET_OPEN_RESULT, 19),
            guid(guid),
            open(open)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            packet << WoWGuid(guid).toGuid128(m_protocol.realmId, m_receiverMapId);
            packet.writeBit(open);
            packet.flushBits();
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
