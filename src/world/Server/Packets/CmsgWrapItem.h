/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgWrapItem : public ManagedPacket
    {
    public:
        int8_t srcBagSlot;
        int8_t srcSlot;
        int8_t destBagSlot;
        int8_t destSlot;

        CmsgWrapItem() : CmsgWrapItem(0, 0, 0, 0)
        {
        }

        CmsgWrapItem(int8_t srcBagSlot, int8_t srcSlot, int8_t destBagSlot, int8_t destSlot) :
            ManagedPacket(CMSG_WRAP_ITEM, 4),
            srcBagSlot(srcBagSlot),
            srcSlot(srcSlot),
            destBagSlot(destBagSlot),
            destSlot(destSlot)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // 2 bit count of positions, then bag and slot of the wrapping paper and of the item
                if (packet.readBits(2) != 2)
                    return false;

                packet >> srcBagSlot >> srcSlot >> destBagSlot >> destSlot;
                return !packet.hadReadFailure();
            }

            packet >> srcBagSlot >> srcSlot >> destBagSlot >> destSlot;
            return true;
        }
    };
}
