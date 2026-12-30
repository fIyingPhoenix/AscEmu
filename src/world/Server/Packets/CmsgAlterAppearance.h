/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class CmsgAlterAppearance : public ManagedPacket
    {
    public:
        uint32_t hair;
        uint32_t hairColor;
        uint32_t facialHairOrPiercing;
        uint32_t skinColor;

        CmsgAlterAppearance() : CmsgAlterAppearance(0, 0, 0, 0)
        {
        }

        CmsgAlterAppearance(uint32_t hair, uint32_t hairColor, uint32_t facialHairOrPiercing, uint32_t skinColor) :
            ManagedPacket(CMSG_ALTER_APPEARANCE, 16),
            hair(hair),
            hairColor(hairColor),
            facialHairOrPiercing(facialHairOrPiercing),
            skinColor(skinColor)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
            {
                // hair style, hair color, facial hair, skin color and face; 7.x adds three more looks
                packet >> hair >> hairColor >> facialHairOrPiercing >> skinColor;
                packet.readSkip<uint32_t>();
                if ((m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
                    packet.readSkip(12);

                return !packet.hadReadFailure();
            }

            if (m_protocol.expansion <= WoW::Expansion::_Cata)
            {
                packet >> hair >> hairColor >> facialHairOrPiercing >> skinColor;
                return true;
            }
            else if (m_protocol.isMop())
            {
                // 5.x: the skin color leads, the facial hair closes
                packet >> skinColor >> hairColor >> hair >> facialHairOrPiercing;
                return true;
            }

            return false;
        }
    };
}
