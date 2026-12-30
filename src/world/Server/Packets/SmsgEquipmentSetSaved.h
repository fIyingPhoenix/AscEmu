/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

namespace AscEmu::Packets
{
    class SmsgEquipmentSetSaved : public ManagedPacket
    {
    public:
        uint32_t setId;
        uint32_t setGuid;

        SmsgEquipmentSetSaved() : SmsgEquipmentSetSaved(0, 0)
        {
        }

        SmsgEquipmentSetSaved(uint32_t setId, uint32_t setGuid) :
            ManagedPacket(SMSG_EQUIPMENT_SET_SAVED, 4 + 4),
            setId(setId),
            setGuid(setGuid)
        {
        }

    protected:
        size_t expectedSize() const override { return 4 + 4; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Dragonflight)))
            {
                // set guid, 7.x the kind of set, then the index
                packet << uint64_t(setGuid);
                if ((m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Dragonflight)))
                    packet << int32_t(0);
                packet << setId;
                return true;
            }

            if (m_protocol.isMop())
            {
                // 5.x: the set guid with the set index between its bits and bytes
                const WoWGuid guid(static_cast<uint64_t>(setGuid));

                packet.writeBit(guid[4]);
                packet.writeBit(guid[1]);
                packet.writeBit(guid[6]);
                packet.writeBit(guid[2]);
                packet.writeBit(guid[7]);
                packet.writeBit(guid[0]);
                packet.writeBit(guid[3]);
                packet.writeBit(guid[5]);
                packet.flushBits();

                packet << uint32_t(setId);

                packet.writeByteSeq(guid[1]);
                packet.writeByteSeq(guid[3]);
                packet.writeByteSeq(guid[7]);
                packet.writeByteSeq(guid[4]);
                packet.writeByteSeq(guid[5]);
                packet.writeByteSeq(guid[0]);
                packet.writeByteSeq(guid[2]);
                packet.writeByteSeq(guid[6]);
                return true;
            }

            if (m_protocol.expansion > WoW::Expansion::_TBC)
            {
                packet << setId;
                packet << WoWGuid(uint64_t(setGuid));

                return true;
            }
            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
