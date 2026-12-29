/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include "Utilities/LocationVector.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class AuctionHouse;
class ItemInterface;
class Player;

//////////////////////////////////////////////////////////////////////////////////////////
// The test bots at the auction house and at the mailbox
//
// A bot that comes to a town with an auctioneer of its side walks to it before it sells to
// the vendor. It posts what is worth more there than at the vendor: items of a quality from
// BotAuction.PostMinQuality up that it cannot wear better itself, and stacks of trade goods
// and gems. Now and then it buys a piece of equipment that is better than its own. Then it
// walks to the mailbox and takes what the auction house sent: the money of a sale, the item
// it bought, the item nobody wanted. That last one goes to the vendor with the rest.
// A bot that stands in a city does the same every ten to twenty minutes.
//
// Everything goes through the auction house and the mail of the core: the auctions of the
// bots are auctions like any other, a player buys them and a bot buys the auction of a
// player, and both are paid by mail.
//
// The price: the vendor price of the item times BotAuction.PriceMultiplier, more for a
// rare or epic item, moved by up to BotAuction.PriceSpreadPercent. An item that is in the
// house already is offered BotAuction.UndercutPercent below its lowest buyout. What would
// then bring less than the vendor pays (with the cut and the deposit of the house in mind)
// is not posted.
//
// Threads:
// - a bot decides and walks in its update. What it does at the auctioneer and at the
//   mailbox runs as a task of its map, between two updates: where the packets of a player
//   are handled
// - the list of a house is not searched for every item of every bot: the world thread
//   makes a summary of a house that bots visit, at most once a minute (the lowest buyout
//   of every item, the equipment on offer, the auctions of the bots)
// - a bot pays a buyout on its map, the world thread closes the auction: it is the thread
//   that removes auctions, so the auction cannot go away in between. When the auction is
//   gone by then the money comes back by mail.

namespace Bots
{
    struct BotState;
    class BotWorld;

    /// where a bot is on its way to the auctioneer and the mailbox (AuctionVisit::stage)
    enum class AuctionStage : uint8_t
    {
        None,           // no visit
        ToAuctioneer,   // walks to the auctioneer
        AtAuctioneer,   // posts and buys (a task of the map)
        ToMailbox,      // walks to the mailbox
        AtMailbox,      // takes its mail (a task of the map)
        Done            // the visit is over, the vendor is next
    };

    /// what a bot remembers of its visit, part of its state
    struct AuctionVisit
    {
        AuctionStage stage = AuctionStage::None;
        uint32_t mapId = 0;                 // the map of the visit
        uint32_t stageUntil = 0;            // ms time at which the bot gives the visit up
        bool hasAuctioneer = false;
        uint32_t auctioneerEntry = 0;
        LocationVector auctioneerPos;
        bool hasMailbox = false;
        LocationVector mailboxPos;

        // a bot in a city
        bool clockSet = false;              // nextVisitAt is set
        uint32_t nextVisitAt = 0;           // ms time of its next visit
    };

    struct AuctionTotals
    {
        uint64_t posted = 0;        // auctions the bots created
        uint64_t bought = 0;        // auctions the bots bought out
        uint64_t mails = 0;         // mails the bots emptied
    };

    class BotAuction
    {
    private:
        BotAuction() = default;
        ~BotAuction() = default;

    public:
        static BotAuction& getInstance();

        BotAuction(BotAuction&&) = delete;
        BotAuction(BotAuction const&) = delete;
        BotAuction& operator=(BotAuction&&) = delete;
        BotAuction& operator=(BotAuction const&) = delete;

        /// World thread, once: where the auctioneers and the mailboxes stand.
        void build(BotWorld const& world);

        /// World thread: closes the auctions the bots bought and renews the summaries of
        /// the houses that bots visit.
        void update(uint32_t diff);

        /// no auction house is touched after this (server shutdown)
        void shutdown();

        /// Map thread, the bot has arrived in a town. True: there is an auctioneer or a
        /// mailbox with mail for it, the bot goes there (see step).
        bool beginVisit(Player& bot, BotState& state);

        /// Map thread, a bot that stands in a city: true when it is time for a visit and
        /// one was started.
        bool beginCityVisit(Player& bot, BotState& state);

        /// Map thread, once per decision while the visit runs. True: the bot is busy with
        /// it. False: the visit is over, what is left in the backpack is for the vendor.
        bool step(Player& bot, BotState& state);

        [[nodiscard]] AuctionTotals getTotals() const;

    private:
        struct Place
        {
            uint32_t mapId = 0;
            LocationVector pos;
            uint32_t teams = 0;
            uint32_t entry = 0;
        };

        /// equipment with a buyout
        struct Offer
        {
            uint32_t auctionId = 0;
            uint32_t entry = 0;
            uint32_t requiredLevel = 0;
            uint32_t ownerGuid = 0;     // low guid
            uint64_t buyout = 0;
        };

        /// what is in a house, as the world thread saw it last
        struct Summary
        {
            std::unordered_map<uint32_t, uint64_t> lowestBuyout;    // of one piece, by item entry
            std::unordered_map<uint32_t, uint32_t> auctionsOfBot;   // by the low guid of the bot
            std::vector<Offer> gear;                                // by required level
            uint32_t botAuctions = 0;
        };

        struct Book
        {
            std::shared_ptr<Summary const> summary;
            uint32_t builtAt = 0;       // ms time
            bool wanted = false;        // a bot asked for it since it was made

            // what the bots did since the summary was made
            std::unordered_map<uint32_t, uint64_t> postedLowest;
            std::unordered_map<uint32_t, uint32_t> postedBy;
            uint32_t posted = 0;
            std::unordered_set<uint32_t> claimed;   // auctions a bot has paid for
        };

        /// the summary of a house and the numbers of one bot in it
        struct Market
        {
            std::shared_ptr<Summary const> summary;
            uint32_t ownAuctions = 0;
            uint32_t botAuctions = 0;
        };

        /// a buyout that a bot has paid for
        struct Purchase
        {
            AuctionHouse* house = nullptr;
            uint32_t auctionId = 0;
            uint32_t entry = 0;
            uint64_t price = 0;
            uint64_t buyerGuid = 0;
        };

        void wantSummary(AuctionHouse* house);
        bool openMarket(AuctionHouse* house, uint32_t guidLow, Market& market);
        [[nodiscard]] uint64_t lowestBuyout(AuctionHouse* house, Market const& market, uint32_t entry) const;
        void notePosted(AuctionHouse* house, uint32_t entry, uint64_t pricePerPiece, uint32_t guidLow);
        bool claim(AuctionHouse* house, uint32_t auctionId);

        [[nodiscard]] std::shared_ptr<Summary const> summarize(AuctionHouse& house) const;
        void completePurchase(Purchase const& purchase);

        void queueStage(Player& bot, AuctionStage stage) const;
        void runStage(Player& bot, BotState& state, AuctionStage stage);
        bool walkTo(Player& bot, BotState& state, LocationVector const& target) const;
        void trade(Player& bot, BotState& state);
        void postAuctions(Player& bot, BotState const& state, ItemInterface& items, AuctionHouse& house, Market const& market);
        void buyUpgrade(Player& bot, BotState const& state, AuctionHouse& house, Market const& market);
        void takeMail(Player& bot);

        std::atomic<bool> m_built = false;
        std::atomic<bool> m_stopped = false;
        std::vector<Place> m_auctioneers;       // written once by build, then only read
        std::vector<Place> m_mailboxes;

        mutable std::mutex m_mutex;             // m_books and m_purchases. Nothing else is locked while it is held.
        std::unordered_map<AuctionHouse*, Book> m_books;
        std::vector<Purchase> m_purchases;
        uint32_t m_summaryTimer = 0;            // world thread

        std::atomic<uint64_t> m_posted = 0;
        std::atomic<uint64_t> m_bought = 0;
        std::atomic<uint64_t> m_mails = 0;
    };
}

#define sBotAuction Bots::BotAuction::getInstance()
