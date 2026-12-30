/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// The groups a search in the group list found. The server keeps no group list, so a search
    /// finds nothing.
    class SmsgLfgListSearchResults : public ManagedPacket
    {
    public:
        SmsgLfgListSearchResults() :
            ManagedPacket(SMSG_LFG_LIST_SEARCH_RESULTS, 6)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isLegion())
                return false;

            // own applications, found groups
            packet << uint16_t(0) << uint32_t(0);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
