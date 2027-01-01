/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <string>

struct PlayerStablePet
{
    uint32_t petNumber;
    uint32_t entry;
    uint32_t level;
    utf8_string name;
    uint32_t displayId = 0;
    uint8_t loyalty = 1;
};

namespace AscEmu::Packets
{
    class MsgListStabledPets : public ManagedPacket
    {
    public:
        WoWGuid guid;
        uint8_t slotCount;
        std::map<uint8_t, PlayerStablePet> const& stableList;

        MsgListStabledPets() : MsgListStabledPets(0, 0, {})
        {
        }

        MsgListStabledPets(uint64_t guid, uint8_t slotCount, std::map<uint8_t, PlayerStablePet> const& stableList) :
            ManagedPacket(MSG_LIST_STABLED_PETS, 8),
            guid(guid),
            slotCount(slotCount),
            stableList(stableList)
        {
        }

    protected:
        size_t expectedSize() const override
        {
            return m_protocol.expansion >= WoW::Expansion::_Cata
                ? 10 + (stableList.size() * 29)
                : 10 + (stableList.size() * 25);
        }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_Shadowlands))
            {
                // 7.x to 9.x: the stable master and the pets, each with slot, number, creature, display, level,
                // whether it is one of the active pets, and its name behind an 8 bit length
                packet.initialize(SMSG_PET_STABLE_LIST, 16 + 4 + stableList.size() * 32);
                packet << guid.toGuid128(m_protocol.realmId, m_receiverMapId);
                packet << static_cast<uint32_t>(stableList.size());
                for (const auto& [slot, stablePet] : stableList)
                {
                    const std::string petName(stablePet.name.c_str());
                    const auto nameLength = static_cast<uint32_t>(std::min<size_t>(petName.length(), 255));

                    packet << int32_t(slot);
                    packet << static_cast<int32_t>(stablePet.petNumber);
                    packet << static_cast<int32_t>(stablePet.entry);
                    packet << static_cast<int32_t>(stablePet.displayId);
                    packet << static_cast<int32_t>(stablePet.level);
                    packet << uint8_t(slot < PET_SLOT_MAX_ACTIVE_SLOT ? 1 : 2);
                    packet.writeBits(nameLength, 8);
                    packet.flushBits();
                    packet.append(petName.data(), nameLength);
                }
                return true;
            }

            packet << guid.getRawGuid() << uint8_t(stableList.size()) << slotCount;
            for (const auto& [slot, stablePet] : stableList)
            {
                if (m_protocol.expansion >= WoW::Expansion::_Cata)
                    packet << int32_t(slot);

                packet << stablePet.petNumber;
                packet << stablePet.entry;
                packet << stablePet.level;
                packet << stablePet.name;
                if (m_protocol.isClassic())
                    packet << uint32_t(stablePet.loyalty);
                // Seems to be some kind of flag; 1 for active pet, 2 or 3 for stabled pet. Any other value breaks the stable window.
                // TODO: verify values for cata
                packet << uint8_t(slot < PET_SLOT_MAX_ACTIVE_SLOT ? 1 : 2);
            }

            return true;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isMainlineAtLeast(WoW::Expansion::_WoD))
            {
                WoWGuid128 stableMaster;
                packet >> stableMaster;
                if (packet.hadReadFailure())
                    return false;

                guid.init(WoWGuid::fromGuid128(stableMaster).getRawGuid());
                return true;
            }

            uint64_t unpackedGuid;
            packet >> unpackedGuid;
            guid.init(unpackedGuid);
            return true;
        }
    };
}
