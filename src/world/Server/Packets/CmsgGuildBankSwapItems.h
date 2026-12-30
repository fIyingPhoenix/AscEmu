/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>


namespace AscEmu::Packets
{
    class CmsgGuildBankSwapItems : public ManagedPacket
    {
    public:
        uint64_t bankGuid;
        uint8_t bankToBank;
        uint8_t tabId;
        uint8_t slotId;
        uint32_t itemEntry;
        uint32_t splitedAmount = 0;

        // banktobank specific
        uint8_t destTabId = 0;
        uint8_t destSlotId = 0;

        // banktoplayer specific
        uint8_t playerBag = 0;
        uint8_t playerSlotId = 255;
        uint8_t toCharNum = 1;
        uint8_t autoStore = 0;

        bool toChar = false;

        CmsgGuildBankSwapItems() : CmsgGuildBankSwapItems(0, 0, 0, 0, 0, 0)
        {
        }

        CmsgGuildBankSwapItems(uint64_t bankGuid, uint8_t bankToBank, uint8_t tabId, uint8_t slotId, uint32_t itemEntry, uint32_t splitedAmount) :
            ManagedPacket(CMSG_GUILD_BANK_SWAP_ITEMS, 21),
            bankGuid(bankGuid),
            bankToBank(bankToBank),
            tabId(tabId),
            slotId(slotId),
            itemEntry(itemEntry),
            splitedAmount(splitedAmount)
        {
        }

        bool deserialise(WorldPacket& packet) override
        {
            if (packet.remaining() < expectedSize())
                return false;

            return internalDeserialise(packet);
        }

    protected:
        size_t expectedSize() const override
        {
            if (m_protocol.isMop())
                return 13; // count, both slots, item, tab and the two bytes holding the bits;
            return m_minimum_size;
        }

        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // banker, bank item, second bank item, inventory position, to slot, count, then the bank only and the
                // auto store bits
                WoWGuid128 banker;
                packet >> banker;
                bankGuid = WoWGuid::fromGuid128(banker).getRawGuid();

                uint8_t bankTab = 0, bankSlot = 0, bankTab1 = 0, bankSlot1 = 0, containerSlot = 0, containerItemSlot = 0, toSlot = 0;
                packet >> bankTab >> bankSlot >> itemEntry >> bankTab1 >> bankSlot1;
                packet.readSkip<uint32_t>();        // second item
                packet.readSkip<uint32_t>();        // bank item count
                packet >> containerSlot >> containerItemSlot >> toSlot >> splitedAmount;

                packet.resetBitPos();
                bankToBank = packet.readBit() ? 1 : 0;
                autoStore = packet.readBit() ? 1 : 0;

                if (bankToBank)
                {
                    tabId = bankTab1;
                    slotId = bankSlot1;
                    destTabId = bankTab;
                    destSlotId = bankSlot;
                }
                else
                {
                    tabId = bankTab;
                    slotId = bankSlot;
                    playerBag = containerSlot;
                    playerSlotId = containerItemSlot;
                    toChar = toSlot != 0;
                }
                return true;
            }

            if (m_protocol.isMop())
            {
                // count, bank slot, direction, item and bank tab, then the banker and the flags of the optional
                // values: second item, inventory position, second bank slot, bank item count and second bank tab
                uint8_t bankSlot = 0;
                uint8_t toSlot = 0;
                uint8_t bankTab = 0;
                packet >> splitedAmount >> bankSlot >> toSlot >> itemEntry >> bankTab;

                WoWGuid banker;
                banker[5] = packet.readBit();
                const bool hasBankTab2 = !packet.readBit();
                banker[1] = packet.readBit();
                const bool hasContainerSlot = !packet.readBit();
                const bool isAutoStore = packet.readBit();
                banker[0] = packet.readBit();
                const bool hasItem2 = !packet.readBit();
                const bool hasBankSlot2 = !packet.readBit();
                banker[2] = packet.readBit();
                const bool isBankOnly = packet.readBit();
                banker[4] = packet.readBit();
                banker[7] = packet.readBit();
                banker[3] = packet.readBit();
                const bool hasContainerItemSlot = !packet.readBit();
                banker[6] = packet.readBit();
                const bool hasBankItemCount = !packet.readBit();

                packet.readByteSeq(banker[2]);
                packet.readByteSeq(banker[6]);
                packet.readByteSeq(banker[5]);
                packet.readByteSeq(banker[4]);
                packet.readByteSeq(banker[0]);
                packet.readByteSeq(banker[3]);
                packet.readByteSeq(banker[1]);
                packet.readByteSeq(banker[7]);

                const size_t optionalSize = (hasItem2 ? 4u : 0u) + (hasContainerSlot ? 1u : 0u) + (hasContainerItemSlot ? 1u : 0u)
                    + (hasBankSlot2 ? 1u : 0u) + (hasBankItemCount ? 4u : 0u) + (hasBankTab2 ? 1u : 0u);
                if (packet.remaining() < optionalSize)
                    return false;

                uint8_t containerSlot = playerBag;
                uint8_t containerItemSlot = playerSlotId;
                uint8_t bankSlot2 = 0;
                uint8_t bankTab2 = 0;

                if (hasItem2)
                    packet.readSkip<uint32_t>();
                if (hasContainerSlot)
                    packet >> containerSlot;
                if (hasContainerItemSlot)
                    packet >> containerItemSlot;
                if (hasBankSlot2)
                    packet >> bankSlot2;
                if (hasBankItemCount)
                    packet.readSkip<uint32_t>();
                if (hasBankTab2)
                    packet >> bankTab2;

                bankGuid = banker.getRawGuid();
                bankToBank = isBankOnly ? 1 : 0;
                autoStore = isAutoStore ? 1 : 0;

                if (isBankOnly)
                {
                    tabId = bankTab2;
                    slotId = bankSlot2;
                    destTabId = bankTab;
                    destSlotId = bankSlot;
                }
                else
                {
                    tabId = bankTab;
                    slotId = bankSlot;
                    playerBag = containerSlot;
                    playerSlotId = containerItemSlot;
                    toCharNum = toSlot;
                    toChar = toSlot != 0;
                }
                return true;
            }

            if (m_protocol.expansion < WoW::Expansion::_Mop)
            {
                packet >> bankGuid >> bankToBank;
                if (bankToBank)
                {
                    packet >> destTabId >> destSlotId;
                    packet.readSkip<uint32_t>();

                    packet >> tabId >> slotId >> itemEntry;
                    packet.readSkip<uint8_t>();

                    packet >> splitedAmount;
                }
                else
                {
                    packet >> tabId >> slotId >> itemEntry >> autoStore;
                    if (autoStore)
                    {
                        packet.readSkip<uint32_t>();
                        packet.readSkip<uint8_t>();
                        packet.readSkip<uint32_t>();
                    }
                    else
                    {
                        packet >> playerBag >> playerSlotId >> toCharNum >> splitedAmount;
                    }

                    toChar = toCharNum > 0;
                }
                return true;
            }

            return false;
        }
    };
}
