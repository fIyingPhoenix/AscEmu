/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    /// The client corrects the flight of a missile whose cast is still running: where it starts,
    /// where it lands, its pitch and its speed.
    class CmsgUpdateMissileTrajectory : public ManagedPacket
    {
    public:
        WoWGuid casterGuid;
        uint32_t spellId = 0;
        float pitch = 0.0f;
        float speed = 0.0f;
        float sourceX = 0.0f;
        float sourceY = 0.0f;
        float sourceZ = 0.0f;
        float destinationX = 0.0f;
        float destinationY = 0.0f;
        float destinationZ = 0.0f;

        CmsgUpdateMissileTrajectory() :
            ManagedPacket(CMSG_UPDATE_MISSILE_TRAJECTORY, 39)
        {
        }

    protected:
        bool internalSerialise(WorldPacket& /*packet*/) override { return false; }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
            {
                // the caster, from 9.x the id of the cast, the movement message that may follow (16 bits, 32 bits from 11.x),
                // the spell, pitch, speed, both positions and a flag for the movement of the caster
                WoWGuid128 caster;
                packet >> caster;

                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Shadowlands))
                {
                    WoWGuid128 castId;
                    packet >> castId;
                }

                if (m_protocol.isMainlineAtLeast(WoW::Expansion::_TheWarWithin))
                    packet.readSkip<uint32_t>();
                else
                    packet.readSkip<uint16_t>();

                int32_t spell = 0;
                packet >> spell >> pitch >> speed;
                packet >> sourceX >> sourceY >> sourceZ;
                packet >> destinationX >> destinationY >> destinationZ;
                if (packet.hadReadFailure() || spell <= 0)
                    return false;

                casterGuid.init(WoWGuid::fromGuid128(caster).getRawGuid());
                spellId = static_cast<uint32_t>(spell);

                // the movement of the caster is not taken from this message
                packet.rfinish();
                return true;
            }

            if (m_protocol.isCata())
            {
                packet >> sourceZ >> sourceX >> pitch >> destinationX >> sourceY >> speed >> destinationY;
                packet.readSkip<uint16_t>();    // the movement message that may follow
                packet >> spellId >> destinationZ;

                WoWGuid caster;
                caster[5] = packet.readBit();
                caster[6] = packet.readBit();
                caster[0] = packet.readBit();
                caster[7] = packet.readBit();
                caster[1] = packet.readBit();
                caster[3] = packet.readBit();
                caster[2] = packet.readBit();
                caster[4] = packet.readBit();

                // the flags of the movement of the caster lie between the mask and the bytes of its guid
                if (packet.readBit())
                {
                    packet.readBit();                               // guid of the mover, byte 2
                    packet.readBit();                               // height change failed
                    const bool hasMovementFlags = !packet.readBit();
                    packet.readBit();                               // spline
                    packet.readBit();                               // byte 4
                    if (hasMovementFlags)
                        packet.readBits(30);
                    packet.readBit();                               // byte 3
                    packet.readBit();                               // pitch
                    const bool hasExtraMovementFlags = packet.readBit();
                    const bool hasTransport = packet.readBit();
                    packet.readBit();                               // byte 7
                    if (hasTransport)
                        packet.readBits(10);                        // guid of the transport, vehicle id, second time
                    packet.readBit();                               // byte 6
                    packet.readBit();                               // facing
                    packet.readBit();                               // time
                    packet.readBit();                               // byte 5
                    packet.readBit();                               // spline elevation
                    packet.readBit();                               // byte 1
                    const bool hasFallData = packet.readBit();
                    packet.readBit();                               // byte 0
                    if (hasFallData)
                        packet.readBit();                           // fall velocity
                    if (hasExtraMovementFlags)
                        packet.readBits(12);
                }

                packet.readByteSeq(caster[2]);
                packet.readByteSeq(caster[1]);
                packet.readByteSeq(caster[3]);
                packet.readByteSeq(caster[7]);
                packet.readByteSeq(caster[6]);
                packet.readByteSeq(caster[4]);
                packet.readByteSeq(caster[0]);
                packet.readByteSeq(caster[5]);
                if (packet.hadReadFailure())
                    return false;

                casterGuid.init(caster.getRawGuid());

                // the movement of the caster is not taken from this message
                packet.rfinish();
                return true;
            }

            if (m_protocol.isWotlk())
            {
                uint64_t caster = 0;
                packet >> caster >> spellId >> pitch >> speed;
                packet >> sourceX >> sourceY >> sourceZ;
                packet >> destinationX >> destinationY >> destinationZ;
                if (packet.hadReadFailure())
                    return false;

                casterGuid.init(caster);

                // a flag and the movement of the caster follow, it is not taken from this message
                packet.rfinish();
                return true;
            }

            return false;
        }
    };
}
