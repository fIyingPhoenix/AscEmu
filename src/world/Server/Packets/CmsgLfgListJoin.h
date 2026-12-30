/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// The leader lists his group
    class CmsgLfgListJoin : public ManagedPacket
    {
    public:
        PremadeGroup::ListingRequest request;

        CmsgLfgListJoin() : ManagedPacket(CMSG_LFG_LIST_JOIN, 4 + 4 + 4)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            return PremadeGroupWire::readListingRequest(packet, m_protocol, request);
        }
    };
}
