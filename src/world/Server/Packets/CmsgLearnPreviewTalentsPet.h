/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "WoWGuid.hpp"

#include <cstdint>
#include <utility>
#include <vector>

namespace AscEmu::Packets
{
    /// the pet talents chosen in the preview, learned in one step
    class CmsgLearnPreviewTalentsPet : public ManagedPacket
    {
    public:
        // a pet has 20 talent points at most, more entries than these are refused
        static constexpr uint32_t maxTalentCountWotlk = 32;
        static constexpr uint32_t maxTalentCountCata = 25;

        WoWGuid guid;
        // talent id and the rank to learn (0 is the first rank)
        std::vector<std::pair<uint32_t, uint32_t>> talents;

        CmsgLearnPreviewTalentsPet() :
            ManagedPacket(CMSG_LEARN_PREVIEW_TALENTS_PET, 8 + 4)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            // 3.x and 4.x: the pet, the count and a talent id with its rank for every entry
            if (!m_protocol.isWotlk() && !m_protocol.isCata())
                return false;

            const uint32_t maxTalentCount = m_protocol.isCata() ? maxTalentCountCata : maxTalentCountWotlk;

            uint64_t unpackedGuid;
            uint32_t talentCount;
            packet >> unpackedGuid >> talentCount;
            guid.init(unpackedGuid);

            if (talentCount > maxTalentCount || packet.remaining() < static_cast<size_t>(talentCount) * 8)
                return false;

            talents.reserve(talentCount);
            for (uint32_t i = 0; i < talentCount; ++i)
            {
                uint32_t talentId;
                uint32_t talentRank;
                packet >> talentId >> talentRank;
                talents.emplace_back(talentId, talentRank);
            }

            return true;
        }
    };
}
