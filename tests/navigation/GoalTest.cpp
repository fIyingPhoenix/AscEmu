/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

// Tests of the rules in BotGoals and BotStock: no server, no data, no clock.

#include "BotGoals.hpp"
#include "BotStock.hpp"

#include <array>
#include <cstdio>

using namespace Bots;

namespace
{
    int failed = 0;
    int checked = 0;

    void check(bool isTrue, char const* text, int line)
    {
        ++checked;
        if (!isTrue)
        {
            ++failed;
            std::printf("FAILED line %d: %s\n", line, text);
        }
    }

#define CHECK(condition) check((condition), #condition, __LINE__)

    constexpr uint32_t Minute = 60000;
    constexpr uint32_t Level = 24;

    GoalOffer offer(GoalKind kind, float benefit, float urgency, uint32_t travelTime = 0)
    {
        GoalOffer result;
        result.kind = kind;
        result.target = 1;
        result.isPossible = true;
        result.benefit = benefit;
        result.urgency = urgency;
        result.travelTime = travelTime;
        return result;
    }

    void testChoice()
    {
        const GoalMemory memory;
        CHECK(chooseGoal({}, memory, Level, 0).index == SIZE_MAX);

        // broken equipment before full bags before a lesson
        std::array offers = { offer(GoalKind::Train, 0.7f, 0.5f), offer(GoalKind::EmptyBags, 0.9f, 0.8f), offer(GoalKind::Repair, 1.0f, 0.9f) };
        CHECK(chooseGoal(offers, memory, Level, 0).index == 2);

        // what is not possible is no choice, no matter what it is worth
        offers[2].isPossible = false;
        CHECK(chooseGoal(offers, memory, Level, 0).index == 1);

        // a short way is better than a long one
        const std::array ways = { offer(GoalKind::Train, 0.7f, 0.7f, 10 * Minute), offer(GoalKind::EmptyBags, 0.7f, 0.7f, Minute) };
        CHECK(chooseGoal(ways, memory, Level, 0).index == 1);

        // ... but the cost of a way has an end, and a small gain is not worth it
        CHECK(scoreOf(offer(GoalKind::Repair, 1.0f, 1.0f, 600 * Minute), 0) > 0.0f);
        const std::array small = { offer(GoalKind::Train, 0.3f, 0.5f, 10 * Minute) };
        CHECK(chooseGoal(small, memory, Level, 0).index == SIZE_MAX);

        GoalOffer dangerous = offer(GoalKind::Train, 0.7f, 0.7f);
        dangerous.danger = 1.0f;
        CHECK(scoreOf(dangerous, 0) < scoreOf(offer(GoalKind::Train, 0.7f, 0.7f), 0));
        CHECK(scoreOf(offer(GoalKind::Train, 5.0f, 5.0f), 0) <= 100.0f);
    }

    void testMemory()
    {
        GoalMemory memory;
        const std::array offers = { offer(GoalKind::Repair, 1.0f, 1.0f), offer(GoalKind::EmptyBags, 0.9f, 0.9f) };

        // the one that failed is left alone, the other one is taken
        CHECK(memory.fail(GoalKind::Repair, 1, GoalFailure::Retry, Level, 1000) == 2 * Minute);
        CHECK(chooseGoal(offers, memory, Level, 2000).index == 1);
        CHECK(!memory.isClosed(GoalKind::Repair, 2, Level, 2000));
        CHECK(!memory.isClosed(GoalKind::Repair, 1, Level, 1000 + 2 * Minute));

        // the pause doubles and is not forgotten when it is over, up to an hour
        CHECK(memory.fail(GoalKind::Repair, 1, GoalFailure::Retry, Level, 5 * Minute) == 4 * Minute);
        for (int i = 0; i < 20; ++i)
            memory.fail(GoalKind::Repair, 1, GoalFailure::Retry, Level, 6 * Minute);
        CHECK(memory.isClosed(GoalKind::Repair, 1, Level, 65 * Minute));
        CHECK(!memory.isClosed(GoalKind::Repair, 1, Level, 66 * Minute));
        CHECK(memory.size() == 1 && memory.getFailures(GoalKind::Repair, 1) == 22);

        // failures count against it also when it is open again
        CHECK(scoreOf(offers[0], 1) < scoreOf(offers[0], 0));

        // it worked: all is forgotten
        memory.succeed(GoalKind::Repair, 1);
        memory.succeed(GoalKind::Repair, 1);
        CHECK(memory.size() == 0 && chooseGoal(offers, memory, Level, 7 * Minute).index == 0);

        // what cannot work waits for the bot to change, not for the time
        CHECK(memory.fail(GoalKind::Train, 7, GoalFailure::Permanent, Level, 0) == 0);
        CHECK(memory.isClosed(GoalKind::Train, 7, Level, 3000 * Minute));
        CHECK(!memory.isClosed(GoalKind::Train, 7, Level + 1, 1));

        // the clock starts again at 0 after 49 days
        GoalMemory wrapped;
        wrapped.fail(GoalKind::Train, 1, GoalFailure::Retry, Level, 0xFFFFFF00u);
        CHECK(wrapped.isClosed(GoalKind::Train, 1, Level, 1000));
        CHECK(!wrapped.isClosed(GoalKind::Train, 1, Level, 3 * Minute));

        // only so many, the oldest one goes
        GoalMemory full;
        for (uint32_t i = 0; i < 100; ++i)
            full.fail(GoalKind::Train, i, GoalFailure::Retry, Level, i);
        CHECK(full.size() == 16);
        CHECK(full.isClosed(GoalKind::Train, 99, Level, 200) && !full.isClosed(GoalKind::Train, 0, Level, 200));
    }

    void testStock()
    {
        StockList stock;
        CHECK(stock.isEmpty() && !stock.keep(5, 20));

        // two recipes with the same material: the larger need, not the sum
        stock.want(5, 10);
        stock.want(5, 30);
        stock.want(5, 20);
        stock.want(0, 20);
        stock.want(6, 0);
        CHECK(stock.getOpen(5) == 30 && stock.getOpen(6) == 0 && stock.getOpen(0) == 0);

        // stacks are kept whole until there is enough, the next one is for sale
        CHECK(stock.keep(5, 20) && stock.getOpen(5) == 10);
        CHECK(stock.keep(5, 20) && stock.getOpen(5) == 0);
        CHECK(!stock.keep(5, 20) && !stock.keep(7, 1));

        // never more than so many of one item, and so many stacks
        StockList large;
        large.want(1, 1000);
        CHECK(large.getOpen(1) == StockList::MaxCount);
        for (uint32_t item = 2; item < 20; ++item)
            large.want(item, 20);

        uint32_t kept = 0;
        for (uint32_t item = 1; item < 20; ++item)
            kept += large.keep(item, 5);
        CHECK(kept == StockList::MaxStacks);
    }

    void testWatch()
    {
        ActivityWatch watch;
        bool hasExpired = false;

        // it gets something done now and then: never said, however long it takes
        for (uint32_t i = 0; i < 1000; ++i)
            hasExpired |= watch.update(1, i / 10, Minute, 15 * Minute);
        CHECK(!hasExpired);

        // nothing done: said once after the limit, then it counts anew
        uint32_t times = 0;
        for (uint32_t i = 0; i < 31; ++i)
            times += watch.update(1, 5000, Minute, 15 * Minute);
        CHECK(times == 2);

        // something else to do
        watch.update(1, 5000, 14 * Minute, 15 * Minute);
        CHECK(!watch.update(2, 5000, 14 * Minute, 15 * Minute) && watch.getIdleTime() == 0);

        // 0: switched off
        for (uint32_t i = 0; i < 100; ++i)
            hasExpired |= watch.update(2, 5000, Minute, 0);
        CHECK(!hasExpired);
    }
}

int main()
{
    testChoice();
    testMemory();
    testWatch();
    testStock();

    std::printf("%d checks, %d failed\n", checked, failed);
    return failed == 0 ? 0 : 1;
}
