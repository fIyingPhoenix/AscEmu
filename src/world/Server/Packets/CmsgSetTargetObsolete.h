/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "WoWGuid.hpp"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgSetTargetObsolete : public ManagedPacket
    {
    public:
        WoWGuid guid;

        CmsgSetTargetObsolete() :
            ManagedPacket(CMSG_SET_TARGET_OBSOLETE, 8)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 1.x and 2.x: the unit the player attacks or assists, as a full guid
            if (!m_protocol.isClassic() && !m_protocol.isTbc())
                return false;

            uint64_t unpackedGuid;
            packet >> unpackedGuid;
            guid.init(unpackedGuid);
            return true;
        }
    };
}
