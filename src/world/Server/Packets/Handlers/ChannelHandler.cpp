/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "Chat/Channel.hpp"
#include "Chat/ChannelMgr.hpp"
#include "Logging/Logger.hpp"
#include "Server/Packets/CmsgJoinChannel.h"
#include "Server/Packets/SmsgChannelMemberCount.h"
#include "Server/Packets/CmsgChannelDisplayList.h"
#include "Server/Packets/CmsgChannelModerate.h"
#include "Server/Packets/CmsgChannelAnnouncements.h"
#include "Server/Packets/CmsgChannelUnban.h"
#include "Server/Packets/CmsgChannelBan.h"
#include "Server/Packets/CmsgChannelKick.h"
#include "Server/Packets/CmsgChannelInvite.h"
#include "Server/Packets/CmsgChannelUnmute.h"
#include "Server/Packets/CmsgChannelMute.h"
#include "Server/Packets/CmsgChannelUnmoderator.h"
#include "Server/Packets/CmsgChannelModerator.h"
#include "Server/Packets/CmsgChannelOwner.h"
#include "Server/Packets/CmsgChannelSetOwner.h"
#include "Server/Packets/CmsgChannelPassword.h"
#include "Server/Packets/CmsgChannelList.h"
#include "Server/Packets/CmsgLeaveChannel.h"
#include "Server/Packets/CmsgGetChannelMemberCount.h"
#include "Server/WorldSession.h"
#include "Server/World.h"
#include "Management/ObjectMgr.hpp"
#include "Utilities/Strings.hpp"
#include "Storage/WDB/WDBStores.hpp"
#include "Storage/WDB/WDBStructures.hpp"

#include <cstdint>
#include <ranges>
#include <string_view>

using namespace AscEmu::Packets;

namespace
{
    /// id of the default channel (General, Trade, ...) a channel name belongs to, 0 for a channel of the players.
    /// The 1.x client joins by name only, the name of a default channel is its pattern with the zone filled in.
    uint32_t findDefaultChannelIdByName(std::string_view channelName)
    {
        for (auto const& channelDbc : sChatChannelsStore | std::views::values)
        {
            const std::string_view pattern = channelDbc.namePattern;
            if (pattern.empty())
                continue;

            const auto placeholder = pattern.find("%s");
            if (placeholder == std::string_view::npos)
            {
                if (pattern == channelName)
                    return channelDbc.id;

                continue;
            }

            const std::string_view prefix = pattern.substr(0, placeholder);
            const std::string_view suffix = pattern.substr(placeholder + 2);
            if (channelName.size() > prefix.size() + suffix.size() && channelName.starts_with(prefix) && channelName.ends_with(suffix))
                return channelDbc.id;
        }

        return 0;
    }
}

void WorldSession::handleChannelJoin(WorldPacket& recvPacket)
{
    CmsgJoinChannel srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    if (srlPacket.channelName.empty())
        return;

    if (getClientProtocol().isClassic())
        srlPacket.dbcId = findDefaultChannelIdByName(srlPacket.channelName);

    if (!sWorld.settings.gm.gmClientChannelName.empty() && AscEmu::Util::Strings::isEqual(sWorld.settings.gm.gmClientChannelName.c_str(), srlPacket.channelName.c_str()) && !hasPermissions())
        return;

    const auto channel = sChannelMgr.getOrCreateChannel(srlPacket.channelName, _player, srlPacket.dbcId);
    if (channel == nullptr)
        return;

    channel->attemptJoin(_player, srlPacket.password.c_str());
    sLogger.debug("ChannelJoin {}", srlPacket.channelName);
}

void WorldSession::handleGetChannelMemberCount(WorldPacket& recvPacket)
{
    CmsgGetChannelMemberCount srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
    {
        SmgsChannelMemberCount managedPacket(srlPacket.name, channel->getChannelFlags(), uint32_t(channel->getMemberCount()));
        sendManagedPacket(managedPacket);
    }
}

void WorldSession::handleChannelLeave(WorldPacket& recvPacket)
{
    CmsgLeaveChannel srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
        channel->leaveChannel(_player);
}

void WorldSession::handleChannelList(WorldPacket& recvPacket)
{
    CmsgChannelList srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
        channel->listMembers(_player, true);
}

void WorldSession::handleChannelPassword(WorldPacket& recvPacket)
{
    CmsgChannelPassword srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
        channel->setPassword(_player, srlPacket.password.c_str());
}

void WorldSession::handleChannelSetOwner(WorldPacket& recvPacket)
{
    CmsgChannelSetOwner srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.setName.c_str(), false);
    if (channel && player)
        channel->setOwner(_player, player);
}

void WorldSession::handleChannelOwner(WorldPacket& recvPacket)
{
    CmsgChannelOwner srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
        channel->getOwner(_player);
}

void WorldSession::handleChannelModerator(WorldPacket& recvPacket)
{
    CmsgChannelModerator srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.modName.c_str(), false);
    if (channel && player)
        channel->giveModerator(_player, player);
}

void WorldSession::handleChannelUnmoderator(WorldPacket& recvPacket)
{
    CmsgChannelUnmoderator srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.unmodName.c_str(), false);
    if (channel && player)
        channel->takeModerator(_player, player);
}

void WorldSession::handleChannelMute(WorldPacket& recvPacket)
{
    CmsgChannelMute srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.muteName.c_str(), false);
    if (channel && player)
        channel->mutePlayer(_player, player);
}

void WorldSession::handleChannelUnmute(WorldPacket& recvPacket)
{
    CmsgChannelUnmute srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.unmuteName.c_str(), false);
    if (channel && player)
        channel->unMutePlayer(_player, player);
}

void WorldSession::handleChannelInvite(WorldPacket& recvPacket)
{
    CmsgChannelInvite srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.inviteName.c_str(), false);
    if (channel && player)
        channel->invitePlayer(_player, player);
}

void WorldSession::handleChannelKick(WorldPacket& recvPacket)
{
    CmsgChannelKick srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.kickName.c_str(), false);
    if (channel && player)
        channel->kickOrBanPlayer(_player, player, false);
}

void WorldSession::handleChannelBan(WorldPacket& recvPacket)
{
    CmsgChannelBan srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto player = sObjectMgr.getPlayer(srlPacket.banName.c_str(), false);
    if (channel && player)
        channel->kickOrBanPlayer(_player, player, true);
}

void WorldSession::handleChannelUnban(WorldPacket& recvPacket)
{
    CmsgChannelUnban srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    const auto playerInfo = sObjectMgr.getCachedCharacterInfoByName(srlPacket.unbanName);
    if (channel && playerInfo)
        channel->unBanPlayer(_player, playerInfo);
}

void WorldSession::handleChannelAnnounce(WorldPacket& recvPacket)
{
    CmsgChannelAnnouncements srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
        channel->enableAnnouncements(_player);
}

void WorldSession::handleChannelModerate(WorldPacket& recvPacket)
{
    CmsgChannelModerate srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
        channel->moderateChannel(_player);
}

void WorldSession::handleChannelRosterQuery(WorldPacket& recvPacket)
{
    CmsgChannelDisplayList srlPacket;
    if (!parsePacket(recvPacket, srlPacket))
        return;

    const auto channel = sChannelMgr.getChannel(srlPacket.name, _player);
    if (channel)
        channel->listMembers(_player, false);
}
