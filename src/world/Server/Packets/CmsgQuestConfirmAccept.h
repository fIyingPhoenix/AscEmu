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
            // the quest id alone in every version
            packet >> questId;
            return !packet.hadReadFailure();
        }
    };
}
