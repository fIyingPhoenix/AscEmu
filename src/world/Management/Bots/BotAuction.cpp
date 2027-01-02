/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotAuction.hpp"
#include "BotGear.hpp"
#include "BotMemory.hpp"
#include "BotMgr.hpp"
#include "BotWorld.hpp"

#include "Logging/Log.hpp"
#include "Logging/Logger.hpp"
#include "Management/AuctionHouse.h"
#include "Management/AuctionMgr.hpp"
#include "Management/ItemInterface.h"
#include "Management/ItemProperties.hpp"
#include "Management/MailMgr.h"
#include "Management/ObjectMgr.hpp"
#include "Map/Maps/WorldMap.hpp"
#include "Movement/MovementManager.h"
#include "Movement/Spline/MoveSpline.h"
#include "Objects/Item.hpp"
#include "Objects/ItemDefines.hpp"
#include "Objects/Units/Players/Player.hpp"
#include "Objects/Units/Players/PlayerDefines.hpp"
#include "Server/ClientProtocol.hpp"
#include "Server/DatabaseDefinition.hpp"
#include "Server/Definitions.h"
#include "Server/World.h"
#include "Server/WorldConfig.h"
#include "Server/WorldSession.h"
#include "Storage/MySQLDataStore.hpp"
#include "Utilities/Random.hpp"
#include "Utilities/Util.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string>
#include <utility>

using namespace Bots;

namespace
{
    constexpr uint32_t MoveIdAuction = 0xB074;
    constexpr uint32_t HearthstoneEntry = 6948;

    // yards around the bot in which it looks for an auctioneer and a mailbox
    constexpr float VisitRange = 200.0f;
    // the bot stands this close before it uses one of them
    constexpr float ReachRange = 4.0f;
    // ... and is still taken as standing there this far away, when the task runs
    constexpr float UseRange = 8.0f;

    constexpr uint32_t WalkTime = 120000;       // ms a bot has to get to the auctioneer or the mailbox
    constexpr uint32_t TaskTime = 15000;        // ms its map has to run the task
    constexpr uint32_t SummaryAge = 60000;      // ms after which the summary of a house is made again

    // an auction has to bring this much more than the vendor pays
    constexpr double VendorMargin = 1.2;
    // a stack of trade goods is posted from this many pieces up (or when it is full)
    constexpr uint32_t SmallestStack = 5;
    // equipment this many levels below the bot is not looked at
    constexpr uint32_t UpgradeLevelSpan = 8;
    // offers a bot compares with what it wears in one visit
    constexpr uint32_t MaxOffersChecked = 40;
    // mails a bot empties in one visit: every item in one is read from the database
    constexpr uint32_t MaxMailsPerVisit = 12;

    // money goes through mails and packets with 32 bit, up to the client of 4.x
    constexpr uint64_t HighestPrice = static_cast<uint64_t>(std::numeric_limits<int32_t>::max());

    /// A mail of the auction house that a bot has emptied: what it says of the price of the
    /// item, for the memory of the bots. The subject is "item:0:kind", kind 2: the auction of
    /// the bot was sold, 3: nobody wanted it.
    void noteAuctionMail(std::string const& subject)
    {
        char* rest = nullptr;
        const unsigned long item = std::strtoul(subject.c_str(), &rest, 10);
        if (item == 0 || rest == nullptr || std::strncmp(rest, ":0:", 3) != 0)
            return;

        const unsigned long kind = std::strtoul(rest + 3, nullptr, 10);
        if (kind == 2 || kind == 3)
            sBotMemory.noteAuction(static_cast<uint32_t>(item), 0, kind == 2);
    }

    float distance2d(LocationVector const& left, LocationVector const& right)
    {
        const float dx = left.x - right.x;
        const float dy = left.y - right.y;
        return std::sqrt(dx * dx + dy * dy);
    }

    /// a time of Util::getMSTime() is reached, also when the counter wrapped around
    bool isReached(uint32_t now, uint32_t time)
    {
        return static_cast<int32_t>(now - time) >= 0;
    }

    double qualityFactor(uint32_t quality)
    {
        switch (quality)
        {
            case ITEM_QUALITY_RARE: return 1.6;
            case ITEM_QUALITY_EPIC: return 3.0;
            default:                return 1.0;
        }
    }

    bool isTradeGood(ItemProperties const& properties)
    {
        return (properties.Class == ITEM_CLASS_TRADEGOODS || properties.Class == ITEM_CLASS_JEWELRY) && properties.MaxCount > 1;
    }

    /// The item may go to the auction house at all: it is not bound, not for a quest,
    /// not made by a spell, not worn down and has no time limit.
    bool isSellable(Item const& item, ItemProperties const& properties)
    {
        if (item.getEntry() == HearthstoneEntry)
            return false;

        if (item.isSoulbound() || item.isAccountbound() || item.hasFlags(ITEM_FLAG_CONJURED) || item.hasFlags(ITEM_FLAG_WRAPPED))
            return false;

        if (properties.Bonding == ITEM_BIND_ON_PICKUP || properties.Bonding == ITEM_BIND_QUEST || properties.Bonding == ITEM_BIND_QUEST2)
            return false;

        switch (properties.Class)
        {
            case ITEM_CLASS_CONTAINER:
            case ITEM_CLASS_MONEY:
            case ITEM_CLASS_QUIVER:
            case ITEM_CLASS_QUEST:
            case ITEM_CLASS_KEY:
            case ITEM_CLASS_PERMANENT:
                return false;
            default:
                break;
        }

        if (properties.QuestId != 0 || properties.ExistingDuration != 0 || properties.ContainerSlots != 0 || item.getDuration() != 0)
            return false;

        return item.getDurability() >= item.getMaxDurability();
    }
}

BotAuction& BotAuction::getInstance()
{
    static BotAuction mInstance;
    return mInstance;
}

void BotAuction::build(BotWorld const& world)
{
    if (m_built.load())
        return;

    for (AuctioneerSpot const& spot : world.auctioneers())
    {
        // an auctioneer without a house in the database sells nothing
        AuctionHouse const* house = sAuctionMgr.getAuctionHouse(spot.entry);
        if (house == nullptr || !house->isEnabled)
            continue;

        Place place;
        place.mapId = spot.mapId;
        place.pos = spot.pos;
        place.teams = spot.teams;
        place.entry = spot.entry;
        m_auctioneers.push_back(place);
    }

    for (MailboxSpot const& spot : world.mailboxes())
    {
        Place place;
        place.mapId = spot.mapId;
        place.pos = spot.pos;
        m_mailboxes.push_back(place);
    }

    sLogger.info("TestBots : auction house: {} auctioneers, {} mailboxes", m_auctioneers.size(), m_mailboxes.size());

    m_built.store(true);
}

void BotAuction::shutdown()
{
    m_stopped.store(true);

    std::lock_guard<std::mutex> guard(m_mutex);
    m_purchases.clear();
    m_books.clear();
}

AuctionTotals BotAuction::getTotals() const
{
    AuctionTotals totals;
    totals.posted = m_posted.load(std::memory_order_relaxed);
    totals.bought = m_bought.load(std::memory_order_relaxed);
    totals.mails = m_mails.load(std::memory_order_relaxed);
    return totals;
}

//////////////////////////////////////////////////////////////////////////////////////////
// World thread

void BotAuction::update(uint32_t diff)
{
    if (!m_built.load() || m_stopped.load())
        return;

    std::vector<Purchase> purchases;
    {
        std::lock_guard<std::mutex> guard(m_mutex);
        purchases.swap(m_purchases);
    }

    for (Purchase const& purchase : purchases)
        completePurchase(purchase);

    m_summaryTimer += diff;
    if (m_summaryTimer < 1000)
        return;

    m_summaryTimer = 0;

    // the houses a bot asked for and that have no summary or an old one
    const uint32_t now = Util::getMSTime();
    std::vector<AuctionHouse*> due;
    {
        std::lock_guard<std::mutex> guard(m_mutex);
        for (const auto& [house, book] : m_books)
        {
            if (book.wanted && (book.summary == nullptr || isReached(now, book.builtAt + SummaryAge)))
                due.push_back(house);
        }
    }

    for (AuctionHouse* house : due)
    {
        std::shared_ptr<Summary const> summary = summarize(*house);

        std::lock_guard<std::mutex> guard(m_mutex);
        Book& book = m_books[house];
        book.summary = std::move(summary);
        book.builtAt = now;
        book.wanted = false;
        book.postedLowest.clear();
        book.postedBy.clear();
        book.posted = 0;
        book.claimed.clear();
    }
}

std::shared_ptr<BotAuction::Summary const> BotAuction::summarize(AuctionHouse& house) const
{
    struct Row
    {
        uint32_t auctionId;
        uint32_t entry;
        uint32_t ownerGuid;
        uint32_t stackCount;
        uint64_t buyout;
    };

    // the list is only copied while the house is locked, the rest is done after it
    std::vector<Row> rows;
    house.visitAuctions([&rows](Auction const& auction)
    {
        rows.push_back({ auction.Id, auction.auctionItem->getEntry(), auction.ownerGuid.getLowGuid(), auction.auctionItem->getStackCount(), auction.buyoutPrice });
    });

    auto summary = std::make_shared<Summary>();
    std::unordered_map<uint32_t, bool> isBotOwner;

    for (Row const& row : rows)
    {
        auto [owner, isNew] = isBotOwner.try_emplace(row.ownerGuid, false);
        if (isNew)
        {
            CachedCharacterInfo const* info = sObjectMgr.getCachedCharacterInfo(row.ownerGuid);
            owner->second = info != nullptr && info->acct >= BotAccountBase;
        }

        if (owner->second)
        {
            ++summary->botAuctions;
            ++summary->auctionsOfBot[row.ownerGuid];
        }

        if (row.buyout == 0)
            continue;

        const uint64_t perPiece = std::max<uint64_t>(1, row.buyout / std::max<uint32_t>(1, row.stackCount));
        auto [lowest, isFirst] = summary->lowestBuyout.try_emplace(row.entry, perPiece);
        if (!isFirst && perPiece < lowest->second)
            lowest->second = perPiece;

        ItemProperties const* properties = sMySQLStore.getItemProperties(row.entry);
        if (properties == nullptr || properties->InventoryType == INVTYPE_NON_EQUIP)
            continue;

        if (properties->Class != ITEM_CLASS_WEAPON && properties->Class != ITEM_CLASS_ARMOR)
            continue;

        Offer offer;
        offer.auctionId = row.auctionId;
        offer.entry = row.entry;
        offer.requiredLevel = properties->RequiredLevel;
        offer.ownerGuid = row.ownerGuid;
        offer.buyout = row.buyout;
        summary->gear.push_back(offer);
    }

    std::sort(summary->gear.begin(), summary->gear.end(), [](Offer const& left, Offer const& right) { return left.requiredLevel < right.requiredLevel; });

    return summary;
}

void BotAuction::completePurchase(Purchase const& purchase)
{
    // The steps of a buyout by a player. This thread is the one that removes auctions from
    // a house, so the auction stays where it is until the end of this function.
    AuctionHouse* house = purchase.house;
    Auction* auction = house->getAuction(purchase.auctionId);

    const std::string subject = std::to_string(purchase.entry) + ":0:0";

    const bool isOpen = auction != nullptr && !auction->isRemoved && auction->auctionItem != nullptr
        && auction->auctionItem->getEntry() == purchase.entry && auction->buyoutPrice == purchase.price
        && auction->ownerGuid.getLowGuid() != WoWGuid::getLowGuidFromRaw(purchase.buyerGuid);

    if (!isOpen)
    {
        // sold, expired or cancelled since the bot looked: its money comes back by mail
        sMailSystem.SendAutomatedMessage(MAIL_TYPE_AUCTION, house->getId(), purchase.buyerGuid, subject, "", static_cast<uint32_t>(purchase.price), 0, 0, MAIL_STATIONERY_AUCTION);
        return;
    }

    // who had bid gets the bid back
    if (auction->highestBidderGuid.getLowGuid() != 0)
    {
        sMailSystem.SendAutomatedMessage(MAIL_TYPE_AUCTION, house->getId(), auction->highestBidderGuid, subject, "", static_cast<uint32_t>(auction->highestBid), 0, 0, MAIL_STATIONERY_AUCTION);

        if (auction->highestBidderGuid.getLowGuid() != WoWGuid::getLowGuidFromRaw(purchase.buyerGuid))
            house->sendAuctionOutBidNotificationPacket(auction, purchase.buyerGuid, purchase.price);
    }

    auction->highestBidderGuid = purchase.buyerGuid;
    auction->highestBid = purchase.price;

    // the house mails the item to the bot and the money to the seller
    house->queueDeletion(auction, AUCTION_REMOVE_WON);
    house->sendAuctionBuyOutNotificationPacket(auction);

    m_bought.fetch_add(1, std::memory_order_relaxed);
}

//////////////////////////////////////////////////////////////////////////////////////////
// The books of the houses (any thread)

void BotAuction::wantSummary(AuctionHouse* house)
{
    std::lock_guard<std::mutex> guard(m_mutex);
    m_books[house].wanted = true;
}

bool BotAuction::openMarket(AuctionHouse* house, uint32_t guidLow, Market& market)
{
    std::lock_guard<std::mutex> guard(m_mutex);

    Book& book = m_books[house];
    book.wanted = true;
    if (book.summary == nullptr)
        return false;

    market.summary = book.summary;
    market.botAuctions = book.summary->botAuctions + book.posted;

    market.ownAuctions = 0;
    if (const auto itr = book.summary->auctionsOfBot.find(guidLow); itr != book.summary->auctionsOfBot.end())
        market.ownAuctions += itr->second;
    if (const auto itr = book.postedBy.find(guidLow); itr != book.postedBy.end())
        market.ownAuctions += itr->second;

    return true;
}

uint64_t BotAuction::lowestBuyout(AuctionHouse* house, Market const& market, uint32_t entry) const
{
    uint64_t lowest = 0;
    if (const auto itr = market.summary->lowestBuyout.find(entry); itr != market.summary->lowestBuyout.end())
        lowest = itr->second;

    // what other bots posted since the summary was made
    std::lock_guard<std::mutex> guard(m_mutex);

    const auto bookItr = m_books.find(house);
    if (bookItr == m_books.end())
        return lowest;

    if (const auto itr = bookItr->second.postedLowest.find(entry); itr != bookItr->second.postedLowest.end())
    {
        if (lowest == 0 || itr->second < lowest)
            lowest = itr->second;
    }

    return lowest;
}

void BotAuction::notePosted(AuctionHouse* house, uint32_t entry, uint64_t pricePerPiece, uint32_t guidLow)
{
    std::lock_guard<std::mutex> guard(m_mutex);

    Book& book = m_books[house];
    ++book.posted;
    ++book.postedBy[guidLow];

    auto [lowest, isFirst] = book.postedLowest.try_emplace(entry, pricePerPiece);
    if (!isFirst && pricePerPiece < lowest->second)
        lowest->second = pricePerPiece;
}

bool BotAuction::claim(AuctionHouse* house, uint32_t auctionId)
{
    std::lock_guard<std::mutex> guard(m_mutex);
    return m_books[house].claimed.insert(auctionId).second;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread: the visit

bool BotAuction::beginVisit(Player& bot, BotState& state)
{
    AuctionVisit& visit = state.auction;
    visit.stage = AuctionStage::None;
    visit.hasAuctioneer = false;
    visit.hasMailbox = false;

    if (!worldConfig.bots.auctionEnabled || !m_built.load() || m_stopped.load() || !bot.isAlive())
        return false;

    const uint32_t mapId = bot.GetMapId();
    const LocationVector own = bot.GetPosition();

    float nearest = VisitRange;
    for (Place const& place : m_auctioneers)
    {
        if (place.mapId != mapId || (place.teams & state.plan.teamBit) == 0)
            continue;

        const float distance = distance2d(place.pos, own);
        if (distance >= nearest)
            continue;

        nearest = distance;
        visit.hasAuctioneer = true;
        visit.auctioneerEntry = place.entry;
        visit.auctioneerPos = place.pos;
    }

    // the mailbox next to the auctioneer, for the way from one to the other
    const LocationVector from = visit.hasAuctioneer ? visit.auctioneerPos : own;
    nearest = VisitRange;
    for (Place const& place : m_mailboxes)
    {
        if (place.mapId != mapId)
            continue;

        const float distance = distance2d(place.pos, from);
        if (distance >= nearest || distance2d(place.pos, own) >= VisitRange)
            continue;

        nearest = distance;
        visit.hasMailbox = true;
        visit.mailboxPos = place.pos;
    }

    const uint32_t now = Util::getMSTime();
    visit.mapId = mapId;
    visit.stageUntil = now + WalkTime;

    if (visit.hasAuctioneer)
    {
        // the summary of the house is made while the bot walks there
        if (AuctionHouse* house = sAuctionMgr.getAuctionHouse(visit.auctioneerEntry))
            wantSummary(house);

        visit.stage = AuctionStage::ToAuctioneer;
        return true;
    }

    if (visit.hasMailbox && bot.m_mailBox != nullptr && bot.m_mailBox->MessageCount() != 0)
    {
        visit.stage = AuctionStage::ToMailbox;
        return true;
    }

    return false;
}

bool BotAuction::beginCityVisit(Player& bot, BotState& state)
{
    if (!worldConfig.bots.auctionEnabled || !m_built.load())
        return false;

    AuctionVisit& visit = state.auction;
    const uint32_t now = Util::getMSTime();

    // the first visit comes at a different time for every bot
    if (!visit.clockSet)
    {
        visit.clockSet = true;
        visit.nextVisitAt = now + 60000 + Util::getRandomUInt(840000);
        return false;
    }

    if (!isReached(now, visit.nextVisitAt) || bot.isInCombat())
        return false;

    visit.nextVisitAt = now + 600000 + Util::getRandomUInt(600000);

    return beginVisit(bot, state);
}

bool BotAuction::step(Player& bot, BotState& state)
{
    AuctionVisit& visit = state.auction;
    if (visit.stage == AuctionStage::None)
        return false;

    const uint32_t now = Util::getMSTime();

    // over, or something came between: the bot died, left the map, did not get there
    if (visit.stage == AuctionStage::Done || m_stopped.load() || !bot.isAlive() || bot.GetMapId() != visit.mapId || isReached(now, visit.stageUntil))
    {
        visit.stage = AuctionStage::None;
        return false;
    }

    switch (visit.stage)
    {
        case AuctionStage::ToAuctioneer:
            if (walkTo(bot, state, visit.auctioneerPos))
            {
                visit.stage = AuctionStage::AtAuctioneer;
                visit.stageUntil = now + TaskTime;
                queueStage(bot, AuctionStage::AtAuctioneer);
            }
            break;

        case AuctionStage::ToMailbox:
            if (walkTo(bot, state, visit.mailboxPos))
            {
                visit.stage = AuctionStage::AtMailbox;
                visit.stageUntil = now + TaskTime;
                queueStage(bot, AuctionStage::AtMailbox);
            }
            break;

        default:
            // the task of the map has not run yet
            break;
    }

    return true;
}

bool BotAuction::walkTo(Player& bot, BotState& state, LocationVector const& target) const
{
    const LocationVector own = bot.GetPosition();
    const float distance = distance2d(own, target);
    if (distance <= ReachRange)
        return true;

    if (state.sitting)
    {
        bot.setStandState(STANDSTATE_STAND);
        state.sitting = false;
    }

    // in front of it, on the side the bot comes from
    const float x = target.x + (own.x - target.x) / distance * 2.0f;
    const float y = target.y + (own.y - target.y) / distance * 2.0f;

    // no way to it: the visit ends here
    if (sBotWalk.approach(bot, state.shortWalk, BotWalk::keyOf(target), LocationVector(x, y, target.z, 0.0f), MoveIdAuction, bot.movespline->Finalized()) == WalkStep::Blocked)
        state.auction.stageUntil = Util::getMSTime();
    return false;
}

void BotAuction::queueStage(Player& bot, AuctionStage stage) const
{
    // An auction and a mail change the items of the bot, the database and lists that other
    // threads use. A player does this with a packet, which its map handles between two
    // updates and not in the update of the player. The same is done here.
    WorldMap* map = bot.getWorldMap();
    const uint32_t guidLow = bot.getGuidLow();

    map->queueMapTask([map, guidLow, stage]()
    {
        Player* player = sObjectMgr.getPlayer(guidLow);
        if (player == nullptr || !player->IsInWorld() || player->getWorldMap() != map || player->isTransferPending() || player->getSession() == nullptr)
            return;

        BotState* state = player->getSession()->getBotState();
        if (state == nullptr || state->auction.stage != stage)
            return;

        sBotAuction.runStage(*player, *state, stage);
    });
}

void BotAuction::runStage(Player& bot, BotState& state, AuctionStage stage)
{
    AuctionVisit& visit = state.auction;
    visit.stage = AuctionStage::Done;

    if (m_stopped.load() || !bot.isAlive() || bot.isInCombat() || bot.GetMapId() != visit.mapId)
        return;

    if (stage == AuctionStage::AtAuctioneer)
    {
        if (distance2d(bot.GetPosition(), visit.auctioneerPos) <= UseRange)
            trade(bot, state);

        // on to the mailbox when there is something in it
        if (visit.hasMailbox && bot.m_mailBox != nullptr && bot.m_mailBox->MessageCount() != 0)
        {
            visit.stage = AuctionStage::ToMailbox;
            visit.stageUntil = Util::getMSTime() + WalkTime;
        }
    }
    else if (stage == AuctionStage::AtMailbox)
    {
        if (distance2d(bot.GetPosition(), visit.mailboxPos) <= UseRange)
            takeMail(bot);
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread, between two updates: at the auctioneer

void BotAuction::trade(Player& bot, BotState& state)
{
    ItemInterface* items = bot.getItemInterface();
    AuctionHouse* house = sAuctionMgr.getAuctionHouse(state.auction.auctioneerEntry);
    if (items == nullptr || house == nullptr || !house->isEnabled)
        return;

    // no summary of the house yet: the next visit
    Market market;
    if (!openMarket(house, bot.getGuidLow(), market))
        return;

    postAuctions(bot, state, *items, *house, market);
    buyUpgrade(bot, state, *house, market);
}

void BotAuction::postAuctions(Player& bot, BotState const& state, ItemInterface& items, AuctionHouse& house, Market const& market)
{
    const auto& settings = worldConfig.bots;

    uint32_t ownAuctions = market.ownAuctions;
    uint32_t botAuctions = market.botAuctions;

    // the time and the deposit as the auction house takes them from a player
    const bool isTbcOrNewer = WoW::isServerExpansionAtLeast(WoW::Expansion::_TBC);
    const uint32_t durationSteps = settings.auctionDurationHours == 12 ? 1u : (settings.auctionDurationHours == 48 ? 4u : 2u);
    const uint32_t durationSeconds = getMinAuctionTime(isTbcOrNewer) * durationSteps;
    const uint32_t durationMultiplier = (durationSeconds / MINUTE) / (isTbcOrNewer ? 240u : 120u);

    const double cut = std::clamp(static_cast<double>(house.cutPercent), 0.0, 0.9);
    const float spread = static_cast<float>(settings.auctionPriceSpreadPercent);

    // what its recipes need is not for sale
    StockList stock = sBotProfession.wantedMaterials(bot, state);

    for (int16_t slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
    {
        if (ownAuctions >= settings.auctionMaxPerBot || botAuctions >= settings.auctionMaxPerHouse)
            break;

        Item* item = items.GetInventoryItem(slot);
        if (item == nullptr)
            continue;

        ItemProperties const* properties = item->getItemProperties();
        if (properties == nullptr || !isSellable(*item, *properties))
            continue;

        const uint32_t stackCount = std::max<uint32_t>(1, item->getStackCount());

        if (stock.keep(item->getEntry(), stackCount))
            continue;

        if (isTradeGood(*properties))
        {
            // whole stacks, not the two pieces of cloth of the last fight
            if (properties->Quality < ITEM_QUALITY_NORMAL || stackCount < std::min(properties->MaxCount, SmallestStack))
                continue;
        }
        else
        {
            if (properties->Quality < settings.auctionPostMinQuality || properties->Quality > ITEM_QUALITY_EPIC)
                continue;

            // what makes the bot stronger is for the bot
            if (settings.upgradeGear && Bots::isGearUpgrade(bot, state.combatRole, *properties))
                continue;
        }

        const uint64_t vendorValue = static_cast<uint64_t>(properties->SellPrice) * stackCount;
        const uint32_t deposit = static_cast<uint32_t>(static_cast<double>(vendorValue) * house.depositPercent * durationMultiplier);

        // Below this the vendor is the better deal: the house keeps its cut of a sale, and
        // the deposit is lost when nobody buys.
        const uint64_t floorPrice = std::max<uint64_t>(1, static_cast<uint64_t>(std::ceil((static_cast<double>(vendorValue) * VendorMargin + deposit) / (1.0 - cut))));

        // an item the vendor does not take is priced by its level
        const double worth = properties->SellPrice != 0 ? static_cast<double>(properties->SellPrice)
            : static_cast<double>(properties->ItemLevel) * 20.0 * (properties->Quality + 1);

        double pricePerPiece = worth * settings.auctionPriceMultiplier * qualityFactor(properties->Quality);
        if (spread > 0.0f)
            pricePerPiece *= 1.0 + static_cast<double>(Util::getRandomFloat(-spread, spread)) / 100.0;

        // The price the bots have learned for it, see BotMemory.hpp: a little above what it was
        // sold at, clearly below what nobody wanted. Now and then the rule above gets its try.
        if (const uint64_t learned = sBotMemory.priceOf(properties->ItemId); learned != 0)
            pricePerPiece = static_cast<double>(learned);

        // the same item is in the house: a little below the cheapest
        if (const uint64_t lowest = lowestBuyout(&house, market, properties->ItemId); lowest != 0)
        {
            const double undercut = static_cast<double>(lowest) * (100.0 - settings.auctionUndercutPercent) / 100.0;
            pricePerPiece = std::min(pricePerPiece, undercut);
        }

        const double wanted = pricePerPiece * stackCount;
        if (wanted < static_cast<double>(floorPrice) || wanted > static_cast<double>(HighestPrice))
            continue;

        const uint64_t buyout = static_cast<uint64_t>(wanted);
        const uint64_t startBid = std::clamp(static_cast<uint64_t>(wanted * static_cast<double>(Util::getRandomFloat(0.6f, 0.85f))), floorPrice, buyout);

        if (!bot.hasEnoughCoinage(deposit))
            continue;

        // from here on the steps of the auction house for a player who sells an item
        auto holder = items.SafeRemoveAndRetreiveItemByGuid(item->getGuid(), false);
        if (holder == nullptr)
            continue;

        bot.modCoinage(-static_cast<int64_t>(deposit));

        if (holder->IsInWorld())
            holder->removeFromWorld();

        holder->setOwner(nullptr);
        holder->m_isDirty = true;
        holder->saveToDB(INVENTORY_SLOT_NOT_SET, 0, true, nullptr);

        auto auction = std::make_unique<Auction>();
        auction->buyoutPrice = buyout;
        auction->expireTime = static_cast<uint32_t>(UNIXTIME) + durationSeconds;
        auction->startPrice = startBid;
        auction->highestBid = 0;
        auction->highestBidderGuid = 0;
        auction->Id = sAuctionMgr.generateAuctionId();
        auction->ownerGuid = bot.getGuidLow();
        auction->auctionItem = std::move(holder);
        auction->isRemoved = false;
        auction->removedType = AUCTION_REMOVE_EXPIRED;
        auction->depositAmount = deposit;

        auction->saveToDB(house.getId());
        house.addAuction(std::move(auction));

        notePosted(&house, properties->ItemId, std::max<uint64_t>(1, buyout / stackCount), bot.getGuidLow());
        sBotMemory.noteAuctionPosted(properties->ItemId, std::max<uint64_t>(1, buyout / stackCount));
        ++ownAuctions;
        ++botAuctions;
        m_posted.fetch_add(1, std::memory_order_relaxed);
    }
}

void BotAuction::buyUpgrade(Player& bot, BotState const& state, AuctionHouse& house, Market const& market)
{
    const auto& settings = worldConfig.bots;
    if (!settings.auctionBuyUpgrades || !settings.upgradeGear || settings.auctionBuyMaxMoneyPercent == 0)
        return;

    // A mail is waiting: what the bot bought last time may be in it. It is put on first,
    // or the bot buys the same kind of piece twice.
    if (bot.m_mailBox == nullptr || bot.m_mailBox->MessageCount() != 0)
        return;

    const uint64_t budget = std::min(bot.getCoinage() * settings.auctionBuyMaxMoneyPercent / 100, HighestPrice);
    if (budget == 0)
        return;

    const uint32_t level = bot.getLevel();
    const uint32_t ownGuid = bot.getGuidLow();
    const std::vector<Offer>& gear = market.summary->gear;

    // from the equipment of its own level down
    auto itr = std::upper_bound(gear.begin(), gear.end(), level, [](uint32_t value, Offer const& offer) { return value < offer.requiredLevel; });
    uint32_t checked = 0;

    while (itr != gear.begin())
    {
        --itr;
        Offer const& offer = *itr;

        if (offer.requiredLevel + UpgradeLevelSpan < level)
            break;

        if (offer.buyout > budget || offer.ownerGuid == ownGuid)
            continue;

        if (++checked > MaxOffersChecked)
            break;

        ItemProperties const* properties = sMySQLStore.getItemProperties(offer.entry);
        if (properties == nullptr || !Bots::isGearUpgrade(bot, state.combatRole, *properties))
            continue;

        // another bot was faster
        if (!claim(&house, offer.auctionId))
            continue;

        // The bot pays now. The world thread closes the auction, the item comes by mail.
        bot.modCoinage(-static_cast<int64_t>(offer.buyout));

        Purchase purchase;
        purchase.house = &house;
        purchase.auctionId = offer.auctionId;
        purchase.entry = offer.entry;
        purchase.price = offer.buyout;
        purchase.buyerGuid = bot.getGuid();

        std::lock_guard<std::mutex> guard(m_mutex);
        m_purchases.push_back(purchase);
        return;
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Map thread, between two updates: at the mailbox

void BotAuction::takeMail(Player& bot)
{
    ItemInterface* items = bot.getItemInterface();
    Mailbox* mailbox = bot.m_mailBox.get();
    if (items == nullptr || mailbox == nullptr)
        return;

    const uint32_t now = static_cast<uint32_t>(UNIXTIME);
    uint32_t taken = 0;

    // a copy of the list: a mail can arrive from another thread at any time
    const MessageMap messages = mailbox->copyMessages();

    for (const auto& [messageId, copy] : messages)
    {
        if (taken >= MaxMailsPerVisit)
            break;

        // only what the auction house sent, and nothing that is still on its way
        if (copy.message_type != MAIL_TYPE_AUCTION || copy.cod != 0 || copy.deleted_flag || now < copy.delivery_time)
            continue;

        if (copy.expire_time != 0 && now > copy.expire_time)
            continue;

        MailMessage* message = mailbox->GetMessageById(messageId);
        if (message == nullptr)
            continue;

        bool isChanged = false;

        // the money, as a player takes it
        if (message->money != 0)
        {
            const bool isOverCap = worldConfig.player.isGoldCapEnabled && bot.getCoinage() + message->money > worldConfig.player.limitGoldAmount;
            if (!isOverCap)
            {
                bot.modCoinage(message->money);
                message->money = 0;
                isChanged = true;
            }
        }

        // the items, as a player takes them
        bool isBagFull = false;
        const std::vector<uint32_t> itemGuids = message->items;
        for (const uint32_t itemGuid : itemGuids)
        {
            const auto listed = std::find(message->items.begin(), message->items.end(), itemGuid);
            if (listed == message->items.end())
                continue;

            auto holder = sObjectMgr.loadItem(itemGuid);
            if (holder == nullptr)
            {
                // the item is not in the database: nobody can take it, the mail would stay for ever
                message->items.erase(listed);
                isChanged = true;
                continue;
            }

            const auto slotResult = items->FindFreeInventorySlot(holder->getItemProperties());
            if (slotResult.Result == 0)
            {
                isBagFull = true;
                break;
            }

            holder->m_isDirty = true;
            Item* item = holder.get();

            auto [addResult, returnedItem] = items->SafeAddItem(std::move(holder), slotResult.ContainerSlot, slotResult.Slot);
            if (!addResult)
            {
                const auto [addResult2, unused] = items->AddItemToFreeSlot(std::move(returnedItem));
                if (!addResult2)
                {
                    isBagFull = true;
                    break;
                }
            }
            else
            {
                item->saveToDB(slotResult.ContainerSlot, slotResult.Slot, true, nullptr);
            }

            message->items.erase(listed);
            isChanged = true;
        }

        if (message->money == 0 && message->items.empty())
        {
            // An empty mail is removed, the mailbox does not fill up. The database is told
            // in the order of the other changes of the mail, so that a mail that was saved
            // a moment ago is not written again after its removal.
            mailbox->DeleteMessage(messageId, false);
            CharacterDatabase.execute("DELETE FROM mailbox WHERE message_id = %u", messageId);
            noteAuctionMail(copy.subject);

            ++taken;
            m_mails.fetch_add(1, std::memory_order_relaxed);
        }
        else if (isChanged)
        {
            sMailSystem.SaveMessageToSQL(message);
        }

        // no room: the rest waits for the next visit, after the vendor
        if (isBagFull)
            break;
    }
}
