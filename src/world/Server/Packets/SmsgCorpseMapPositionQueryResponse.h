/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

#include <cstdint>

namespace AscEmu::Packets
{
    /// position of the corpse relative to the transport it lies on, all 0 for a corpse on the ground
    class SmsgCorpseMapPositionQueryResponse : public ManagedPacket
    {
    public:
        float x;
        float y;
        float z;
        float o;

        SmsgCorpseMapPositionQueryResponse() : SmsgCorpseMapPositionQueryResponse(0.0f, 0.0f, 0.0f, 0.0f)
        {
        }

        SmsgCorpseMapPositionQueryResponse(float x, float y, float z, float o) :
            ManagedPacket(SMSG_CORPSE_MAP_POSITION_QUERY_RESPONSE, 4 * 4),
            x(x),
            y(y),
            z(z),
            o(o)
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size; }

        bool internalSerialise(WorldPacket& packet) override
        {
            // 3.x to 5.x: four floats
            if (!m_protocol.isWotlk() && !m_protocol.isCata() && !m_protocol.isMop())
                return false;

            packet << x << y << z << o;
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
