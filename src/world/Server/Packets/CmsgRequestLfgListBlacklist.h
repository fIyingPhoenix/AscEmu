/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

namespace AscEmu::Packets
{
    /// The client asks for the activities it cannot list or search. No payload.
    class CmsgRequestLfgListBlacklist : public ManagedPacket
    {
    public:
        CmsgRequestLfgListBlacklist() : ManagedPacket(CMSG_REQUEST_LFG_LIST_BLACKLIST, 0)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& /*packet*/) override
        {
            return PremadeGroupWire::hasTicket(m_protocol);
        }
    };
}
