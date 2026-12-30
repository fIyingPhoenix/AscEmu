/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include <cstdint>
#include <string>
#include <utility>

namespace AscEmu::Packets
{
    enum ReferAFriendError : uint32_t
    {
        REFER_A_FRIEND_ERROR_NOT_REFERRED_BY    = 1,
        REFER_A_FRIEND_ERROR_NO_TARGET          = 8,
        REFER_A_FRIEND_ERROR_NOT_IN_GROUP       = 9
    };

    class SmsgReferAFriendFailure : public ManagedPacket
    {
    public:
        uint32_t error;
        std::string targetName;

        SmsgReferAFriendFailure() : SmsgReferAFriendFailure(0)
        {
        }

        SmsgReferAFriendFailure(uint32_t error, std::string targetName = "") :
            ManagedPacket(SMSG_REFER_A_FRIEND_FAILURE, 4),
            error(error),
            targetName(std::move(targetName))
        {
        }

    protected:
        size_t expectedSize() const override { return 4 + targetName.size() + 1; }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isTbc() && !m_protocol.isWotlk())
                return false;

            packet << error;

            // only this error names the player
            if (error == REFER_A_FRIEND_ERROR_NOT_IN_GROUP)
                packet << targetName;

            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
