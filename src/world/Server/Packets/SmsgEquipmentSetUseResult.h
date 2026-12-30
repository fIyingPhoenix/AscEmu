/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgEquipmentSetUseResult : public ManagedPacket
    {
    public:
        uint8_t result;
        uint64_t setGuid = 0;

        SmsgEquipmentSetUseResult() : SmsgEquipmentSetUseResult(0)
        {
        }

        SmsgEquipmentSetUseResult(uint8_t result, uint64_t setGuid = 0) :
            ManagedPacket(SMSG_EQUIPMENT_SET_USE_RESULT, 0),
            result(result),
            setGuid(setGuid)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return 1;
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.expansion <= WoW::Expansion::_TBC)
                return false;

            // 11.x and later: the result in four bytes, then the set
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
            {
                packet << int32_t(result) << setGuid;
                return true;
            }

            // 7.x to 10.x name the set
            if ((m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Dragonflight)))
                packet << setGuid;

            packet << result;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
