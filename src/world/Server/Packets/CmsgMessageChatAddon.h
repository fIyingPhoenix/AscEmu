/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "ManagedPacket.h"
#include "Chat/ChatDefines.hpp"
#include "Version/VersionRegistry.hpp"

#include <cstdint>
#include <string>

namespace AscEmu::Packets
{
    /// 4.x: an addon message, one client opcode per target (party, raid, battleground, guild, officer, whisper)
    class CmsgMessageChatAddon : public ManagedPacket
    {
    public:
        uint8_t type = 0xFF;
        std::string prefix;
        std::string message;
        std::string target;

        CmsgMessageChatAddon() : ManagedPacket(CMSG_MESSAGECHAT_ADDON_PARTY, 2)
        {
        }

    protected:
        bool internalDeserialise(WorldPacket& packet) override
        {
            if (m_protocol.isWoD() || m_protocol.isLegion())
            {
                // 6.x and 7.x: [9 bit target length,] 5 bit prefix length, text length (8 bits on 6.x, 9 bits on 7.x), then the texts
                const uint32_t textLengthBits = m_protocol.isWoD() ? 8 : 9;
                bool hasTarget = false;

                switch (Version::opcodeIdForHex(packet.getOpcode(), m_protocol))
                {
                    case CMSG_MESSAGECHAT_ADDON_WHISPER:
                        type = CHAT_MSG_WHISPER;
                        hasTarget = true;
                        break;
                    case CMSG_MESSAGECHAT_ADDON_RAID:           type = CHAT_MSG_RAID; break;
                    case CMSG_MESSAGECHAT_ADDON_PARTY:          type = CHAT_MSG_PARTY; break;
                    case CMSG_MESSAGECHAT_ADDON_OFFICER:        type = CHAT_MSG_OFFICER; break;
                    case CMSG_MESSAGECHAT_ADDON_GUILD:          type = CHAT_MSG_GUILD; break;
                    case CMSG_CHAT_ADDON_MESSAGE_INSTANCE_CHAT: type = CHAT_MSG_BATTLEGROUND; break;
                    default:
                        return false;
                }

                const uint32_t targetLength = hasTarget ? packet.readBits(9) : 0;
                const uint32_t prefixLength = packet.readBits(5);
                const uint32_t messageLength = packet.readBits(static_cast<int32_t>(textLengthBits));
                target = packet.readString(targetLength);
                prefix = packet.readString(prefixLength);
                message = packet.readString(messageLength);
                return !packet.hadReadFailure();
            }

            if (m_protocol.isMop())
            {
                // 5.x: only the whisper is known: the lengths of target, text and prefix, then target, prefix and text
                if (Version::opcodeIdForHex(packet.getOpcode(), m_protocol) != CMSG_MESSAGECHAT_ADDON_WHISPER)
                    return false;

                type = CHAT_MSG_WHISPER;
                const uint32_t targetLength = packet.readBits(9);
                const uint32_t messageLength = packet.readBits(8);
                const uint32_t prefixLength = packet.readBits(5);
                target = packet.readString(targetLength);
                prefix = packet.readString(prefixLength);
                message = packet.readString(messageLength);
                return !packet.hadReadFailure();
            }

            if (!m_protocol.isCata())
                return false;

            switch (Version::opcodeIdForHex(packet.getOpcode(), m_protocol))
            {
                case CMSG_MESSAGECHAT_ADDON_WHISPER:
                {
                    type = CHAT_MSG_WHISPER;
                    const uint32_t messageLength = packet.readBits(9);
                    const uint32_t prefixLength = packet.readBits(5);
                    const uint32_t targetLength = packet.readBits(10);
                    message = packet.readString(messageLength);
                    prefix = packet.readString(prefixLength);
                    target = packet.readString(targetLength);
                } break;
                case CMSG_MESSAGECHAT_ADDON_RAID:
                case CMSG_MESSAGECHAT_ADDON_BATTLEGROUND:
                {
                    type = Version::opcodeIdForHex(packet.getOpcode(), m_protocol) == CMSG_MESSAGECHAT_ADDON_RAID ? CHAT_MSG_RAID : CHAT_MSG_BATTLEGROUND;
                    const uint32_t prefixLength = packet.readBits(5);
                    const uint32_t messageLength = packet.readBits(9);
                    prefix = packet.readString(prefixLength);
                    message = packet.readString(messageLength);
                } break;
                case CMSG_MESSAGECHAT_ADDON_PARTY:
                case CMSG_MESSAGECHAT_ADDON_OFFICER:
                {
                    type = Version::opcodeIdForHex(packet.getOpcode(), m_protocol) == CMSG_MESSAGECHAT_ADDON_PARTY ? CHAT_MSG_PARTY : CHAT_MSG_OFFICER;
                    const uint32_t prefixLength = packet.readBits(5);
                    const uint32_t messageLength = packet.readBits(9);
                    message = packet.readString(messageLength);
                    prefix = packet.readString(prefixLength);
                } break;
                case CMSG_MESSAGECHAT_ADDON_GUILD:
                {
                    type = CHAT_MSG_GUILD;
                    const uint32_t messageLength = packet.readBits(9);
                    const uint32_t prefixLength = packet.readBits(5);
                    message = packet.readString(messageLength);
                    prefix = packet.readString(prefixLength);
                } break;
                default:
                    return false;
            }

            return true;
        }
    };
}
