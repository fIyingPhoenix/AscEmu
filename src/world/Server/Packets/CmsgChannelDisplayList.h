/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"

namespace AscEmu::Packets
{
    class CmsgChannelDisplayList : public ManagedPacket
    {
    public:
        std::string name;

        CmsgChannelDisplayList() : CmsgChannelDisplayList("")
        {
        }

        CmsgChannelDisplayList(std::string name) :
            ManagedPacket(CMSG_CHANNEL_DISPLAY_LIST, 0),
            name(name)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isMainlineAtLeast(WoW::Expansion::_Legion))
            {
                // 7 bit length, then the channel
                const uint32_t channelLen = packet.readBits(7);
                name = packet.readString(channelLen);

                return !packet.hadReadFailure();
            }

            packet >> name;
            return true;
        }
    };
}
