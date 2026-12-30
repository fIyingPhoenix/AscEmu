/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>

#include "Management/EquipmentSetMgr.h"

namespace AscEmu::Packets
{
    class SmsgEquipmentSetList : public ManagedPacket
    {
    public:
        const EquipmentSetStorage& equipmentSetStore;

        SmsgEquipmentSetList(const EquipmentSetStorage& equipmentSetStore) :
            ManagedPacket(SMSG_EQUIPMENT_SET_LIST, 0),
            equipmentSetStore(equipmentSetStore)
        {
        }

    protected:
        size_t expectedSize() const override { return equipmentSetStore.size(); }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || (m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
            {
                // 6.x and 7.x: count; per set (7.x: its kind first) guid, index, mask of ignored slots, the item of every
                // slot (7.x: with an appearance), 7.x two enchantments and a flag for a specialisation, name and icon
                packet.setOpcode(SMSG_LOAD_EQUIPMENT_SET);

                uint32_t count = 0;
                for (const auto& [storedGuid, set] : equipmentSetStore)
                {
                    if (set)
                        ++count;
                }

                packet << count;
                for (const auto& [storedGuid, set] : equipmentSetStore)
                {
                    if (!set)
                        continue;

                    if ((m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
                        packet << int32_t(0);                           // equipment

                    packet << uint64_t(set->setGuid);
                    packet << uint32_t(set->setId);

                    uint32_t ignoreMask = 0;
                    for (uint32_t i = 0; i < set->itemGuid.size(); ++i)
                    {
                        if (set->itemGuid[i] == 0)
                            ignoreMask |= 1U << i;
                    }
                    packet << ignoreMask;

                    for (uint32_t i = 0; i < set->itemGuid.size(); ++i)
                    {
                        if (set->itemGuid[i] != 0)
                            packet << WoWGuid128::realmSpecific(HighGuid128::Item, m_protocol.realmId, set->itemGuid[i]);
                        else
                            packet << WoWGuid128();

                        if ((m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
                            packet << int32_t(0);                       // appearance
                    }

                    if ((m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion) && m_protocol.isMainlineAtMost(WoW::Expansion::_BfA)))
                    {
                        packet << int32_t(0) << int32_t(0);             // enchantments
                        packet.writeBit(false);                         // specialisation
                    }

                    const auto nameLength = static_cast<uint32_t>(set->setName.size() > 255 ? 255 : set->setName.size());
                    const auto iconLength = static_cast<uint32_t>(set->iconName.size() > 511 ? 511 : set->iconName.size());
                    packet.writeBits(nameLength, 8);
                    packet.writeBits(iconLength, 9);
                    packet.flushBits();
                    packet.append(reinterpret_cast<const uint8_t*>(set->setName.data()), nameLength);
                    packet.append(reinterpret_cast<const uint8_t*>(set->iconName.data()), iconLength);
                }

                return true;
            }

            if (m_protocol.expansion > WoW::Expansion::_TBC && !m_protocol.isMop())
            {
                packet << uint32_t(equipmentSetStore.size());

                for (const auto& [setGuid, set] : equipmentSetStore)
                {
                    if (!set)
                        continue;

                    packet << WoWGuid(uint64_t(set->setGuid));
                    packet << uint32_t(set->setId);
                    packet << std::string(set->setName);
                    packet << std::string(set->iconName);

                    for (uint32_t i = 0; i < set->itemGuid.size(); ++i)
                    {
                        packet << WoWGuid(WoWGuid::createItemGuid(set->itemGuid[i]));
                    }
                }

                return true;
            }
            return false;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
