/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "PremadeGroupWire.h"

namespace AscEmu::Packets
{
    /// The client asks whether its group is listed. No payload.
    class CmsgLfgListGetStatus : public ManagedPacket
    {
    public:
        CmsgLfgListGetStatus() : ManagedPacket(CMSG_LFG_LIST_GET_STATUS, 0)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& /*packet*/) override
        {
            return PremadeGroupWire::hasTicket(m_protocol);
        }
    };
}
