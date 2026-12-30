/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// A player opens the black market at its keeper.
    class CmsgBlackMarketOpen : public ManagedPacket
    {
    public:
        WoWGuid guid;

        CmsgBlackMarketOpen() :
            ManagedPacket(CMSG_BLACK_MARKET_OPEN, 0)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& /*packet*/) override { return false; }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            WoWGuid128 keeperGuid;
            packet >> keeperGuid;
            guid = WoWGuid::fromGuid128(keeperGuid);
            return !packet.hadReadFailure();
        }
    };
}
