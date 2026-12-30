/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>
#include <vector>

namespace AscEmu::Packets
{
    class SmsgMountspecialAnim : public ManagedPacket
    {
    public:
        uint64_t playerGuid;

        /// 9.x and later: the visual kits the client chose for the animation and the variation of the sequence
        std::vector<int32_t> spellVisualKitIds;
        int32_t sequenceVariation = 0;

        SmsgMountspecialAnim() : SmsgMountspecialAnim(0)
        {
        }

        SmsgMountspecialAnim(uint64_t playerGuid) :
            ManagedPacket(SMSG_MOUNTSPECIAL_ANIM, 0),
            playerGuid(playerGuid)
        {
        }

    protected:

        size_t expectedSize() const override { return 8; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
            {
                // the unit, the number of visual kits, the variation, the kits
                packet << WoWGuid(playerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << static_cast<uint32_t>(spellVisualKitIds.size());
                packet << sequenceVariation;
                for (const auto kitId : spellVisualKitIds)
                    packet << kitId;
                return true;
            }

            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
                packet << WoWGuid(playerGuid).toGuid128(m_protocol.realmId, m_receiverMapId);
            else
                packet << playerGuid;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
