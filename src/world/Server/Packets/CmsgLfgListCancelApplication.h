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
    /// A player takes his application back
    class CmsgLfgListCancelApplication : public ManagedPacket
    {
    public:
        PremadeGroup::Ticket applicationTicket;

        CmsgLfgListCancelApplication() : ManagedPacket(CMSG_LFG_LIST_CANCEL_APPLICATION, 14)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (!PremadeGroupWire::hasTicket(m_protocol))
                return false;

            PremadeGroupWire::readTicket(packet, m_protocol, applicationTicket);
            return !packet.hadReadFailure();
        }
    };
}
