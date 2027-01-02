/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Platform/SymbolVisibility.hpp"
#include "GossipDefines.hpp"

#include <cstdint>
#include <map>
#include <string>

struct QuestProperties;
class Player;

/// Notes what a player could choose in the last menu that was sent, for as long as it lives and
/// for its own thread. For somebody without a client, who has no window to click in.
class GossipRecorder
{
public:
    GossipRecorder();
    ~GossipRecorder();

    GossipRecorder(GossipRecorder const&) = delete;
    GossipRecorder& operator=(GossipRecorder const&) = delete;

    /// The first option of the last menu that is free and asks for no text. Each menu is
    /// answered once: false until the next one is sent.
    bool takeChoice(uint32_t& option, uint32_t& gossipId);

    /// a menu is sent
    static void note(uint32_t gossipId, std::map<uint32_t, GossipItem> const& items);

private:
    GossipRecorder* m_previous = nullptr;
    bool m_hasChoice = false;
    uint32_t m_option = 0;
    uint32_t m_gossipId = 0;
};

class SERVER_DECL GossipMenu
{
public:
    GossipMenu(uint64_t senderGuid, uint32_t textId, uint32_t sessionLanguage = 0, uint32_t gossipId = 0);

    void addItem(uint8_t icon, uint32_t textId, uint32_t id, std::string text = "", uint32_t boxMoney = 0, std::string boxMessage = "", bool isCoded = false);
    void removeItem(uint32_t id);

    void addQuest(QuestProperties const* questProperties, uint8_t icon);
    void removeQuest(uint32_t questId);

    uint32_t getTextID() const { return m_textId; }
    uint32_t getLanguage() const { return m_sessionLanguage; }

    void setTextID(uint32_t textid) { m_textId = textid; }
    void setLanguage(uint32_t language) { m_sessionLanguage = language; }

    void sendGossipPacket(Player* player) const;
    static void sendSimpleMenu(uint64_t guid, uint32_t textId, Player* player);
    static void sendQuickMenu(uint64_t guid, uint32_t textId, Player* player, uint32_t itemId, uint8_t itemIcon, std::string itemText, uint32_t requiredMoney = 0, std::string moneyText = "", bool extra = false);

    static void senGossipComplete(Player* player);

    uint32_t m_textId;
    uint32_t m_sessionLanguage;
    uint32_t m_gossipId;
    uint64_t m_senderGuid;

    std::map<uint32_t, GossipItem> _gossipItemMap;
    std::map<uint32_t, GossipQuestItem> _gossipQuestMap;
};
