/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgQuestlogSwapQuest : public ManagedPacket
    {
    public:
        uint8_t firstSlot;
        uint8_t secondSlot;

        CmsgQuestlogSwapQuest() : CmsgQuestlogSwapQuest(0, 0)
        {
        }

        CmsgQuestlogSwapQuest(uint8_t firstSlot, uint8_t secondSlot) :
            ManagedPacket(CMSG_QUESTLOG_SWAP_QUEST, 2),
            firstSlot(firstSlot),
            secondSlot(secondSlot)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 1.x to 3.x: the two slots of the quest log that change places
            if (!m_protocol.isClassic() && !m_protocol.isTbc() && !m_protocol.isWotlk())
                return false;

            packet >> firstSlot >> secondSlot;
            return true;
        }
    };
}
