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
    /// 4.x: result of an arena team command; the texts fill the message the client shows
    class SmsgArenaTeamCommandResult : public ManagedPacket
    {
    public:
        uint32_t action;
        uint32_t result;
        std::string teamName;
        std::string playerName;

        SmsgArenaTeamCommandResult() : SmsgArenaTeamCommandResult(0, 0, "", "")
        {
        }

        SmsgArenaTeamCommandResult(uint32_t action, uint32_t result, std::string teamName, std::string playerName) :
            ManagedPacket(SMSG_ARENA_TEAM_COMMAND_RESULT, 2 + 4 + 4),
            action(action),
            result(result),
            teamName(std::move(teamName)),
            playerName(std::move(playerName))
        {
        }

    protected:
        size_t expectedSize() const override { return m_minimum_size + teamName.length() + playerName.length(); }

        bool internalSerialise(WorldPacket& packet) override
        {
            if (!m_protocol.isCata())
                return false;

            packet.writeBits(static_cast<uint32_t>(playerName.length()), 7);
            packet.writeBits(static_cast<uint32_t>(teamName.length()), 8);
            packet.flushBits();

            packet.writeString(playerName);
            packet << action;
            packet << result;
            packet.writeString(teamName);
            return true;
        }

        bool internalDeserialise(WorldPacket& /*packet*/) override { return false; }
    };
}
