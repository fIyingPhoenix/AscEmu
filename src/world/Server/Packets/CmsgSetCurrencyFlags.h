/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// the player marks a currency as unused or shows it on the backpack
    class CmsgSetCurrencyFlags : public ManagedPacket
    {
    public:
        uint32_t flags;
        uint32_t currencyId;

        CmsgSetCurrencyFlags() : CmsgSetCurrencyFlags(0, 0)
        {
        }

        CmsgSetCurrencyFlags(uint32_t flags, uint32_t currencyId) :
            ManagedPacket(CMSG_SET_CURRENCY_FLAGS, 4 + 4),
            flags(flags),
            currencyId(currencyId)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 4.x and 5.x: the flags, then the currency
            if (!m_protocol.isCata() && !m_protocol.isMop())
                return false;

            packet >> flags >> currencyId;
            return true;
        }
    };
}
