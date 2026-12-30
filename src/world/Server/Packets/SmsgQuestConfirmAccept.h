/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>
#include <string>
#include <utility>

namespace AscEmu::Packets
{
    class SmsgQuestConfirmAccept : public ManagedPacket
    {
    public:
        uint32_t questId;
        std::string title;
        uint64_t starterGuid;

        SmsgQuestConfirmAccept() : SmsgQuestConfirmAccept(0, "", 0)
        {
        }

        SmsgQuestConfirmAccept(uint32_t questId, std::string title, uint64_t starterGuid) :
            ManagedPacket(SMSG_QUEST_CONFIRM_ACCEPT, 4 + 1 + 8),
            questId(questId),
            title(std::move(title)),
            starterGuid(starterGuid)
        {
        }

    protected:
        size_t expectedSize() const override { return 4 + title.size() + 1 + 8; }

        bool internalSerialise(WorldPacket& packet) override
        {
            // 1.x to 3.x: quest, its title and the group member who started it
            if (m_protocol.expansion > WoW::Expansion::_WotLK)
                return false;

            packet << questId << title << starterGuid;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
