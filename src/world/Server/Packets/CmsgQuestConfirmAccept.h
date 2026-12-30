/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgQuestConfirmAccept : public ManagedPacket
    {
    public:
        uint32_t questId;

        CmsgQuestConfirmAccept() : CmsgQuestConfirmAccept(0)
        {
        }

        CmsgQuestConfirmAccept(uint32_t questId) :
            ManagedPacket(CMSG_QUEST_CONFIRM_ACCEPT, 4),
            questId(questId)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.expansion > WoW::Expansion::_WotLK && !m_protocol.isWoD() && !m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
                return false;

            packet >> questId;
            return true;
        }
    };
}
