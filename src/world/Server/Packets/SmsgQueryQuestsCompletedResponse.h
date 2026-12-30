/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>
#include <set>
#include <utility>

namespace AscEmu::Packets
{
    class SmsgQueryQuestsCompletedResponse : public ManagedPacket
    {
    public:
        std::set<uint32_t> questIds;

        SmsgQueryQuestsCompletedResponse() : SmsgQueryQuestsCompletedResponse(std::set<uint32_t>{})
        {
        }

        SmsgQueryQuestsCompletedResponse(std::set<uint32_t> questIds) :
            ManagedPacket(SMSG_QUERY_QUESTS_COMPLETED_RESPONSE, 4),
            questIds(std::move(questIds))
        {
        }

    protected:
        size_t expectedSize() const override { return 4 + questIds.size() * 4; }

        bool internalSerialise(WorldPacket& packet) override
        {
            // 3.3 and 4.x: count and ids of the quests the character was rewarded for
            if (!m_protocol.isWotlk() && !m_protocol.isCata())
                return false;

            packet << static_cast<uint32_t>(questIds.size());
            for (const uint32_t questId : questIds)
                packet << questId;

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
