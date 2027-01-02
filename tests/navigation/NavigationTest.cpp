/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

// Tests of the rules in BotNavigation: no server, no data, no clock.

#include "BotNavigation.hpp"

#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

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

    constexpr uint32_t Look = 400;      // ms between two looks, as the bots do it
    constexpr WatchRules Rules;

    struct Outcome
    {
        WalkAdvice last = WalkAdvice::GoOn;
        uint32_t time = 0;              // ms until it was given up, or the whole run
        int steers = 0;
        int replans = 0;
        int avoids = 0;
        int retreats = 0;
        WalkFailure failure = WalkFailure::None;
    };

    /// `walk(time)`: where the bot is and how far it still has to go
    Outcome run(ProgressWatch& watch, uint32_t length, std::function<std::pair<NavPoint, float>(uint32_t)> const& walk)
    {
        Outcome outcome;
        for (uint32_t time = 0; time < length; time += Look)
        {
            const auto [own, remaining] = walk(time);
            outcome.last = watch.update(own, remaining, Look, Rules);
            outcome.time = time;
            outcome.steers += outcome.last == WalkAdvice::Steer;
            outcome.replans += outcome.last == WalkAdvice::Replan;
            outcome.avoids += outcome.last == WalkAdvice::Avoid;
            outcome.retreats += outcome.last == WalkAdvice::Retreat;
            if (outcome.last == WalkAdvice::GiveUp)
                break;
        }
        outcome.failure = watch.getFailure();
        return outcome;
    }

    void testMount()
    {
        // 4 s on foot, 3 s for the mount and 2 s on it
        TravelClock clock;
        clock.walkSpeed = 7.0f;
        clock.rideSpeed = 14.0f;
        clock.mountTime = 3000;
        CHECK(!clock.isRideFaster(28.0f));
        CHECK(clock.travelTime(28.0f) == 4000);

        CHECK(clock.isRideFaster(840.0f));
        CHECK(clock.travelTime(840.0f) == 63000);

        // the same time is no reason to change, and neither is a small gain
        CHECK(!clock.isRideFaster(42.0f));
        clock.minGain = 2000;
        CHECK(!clock.isRideFaster(60.0f));
        CHECK(clock.isRideFaster(80.0f));

        // it sits on it already: it stays on it
        clock.mountTime = 0;
        CHECK(clock.isRideFaster(20.0f));

        // no mount, and no speed at all
        clock.rideSpeed = 0.0f;
        CHECK(!clock.isRideFaster(5000.0f));
        clock.walkSpeed = 0.0f;
        CHECK(clock.walkTime(100.0f) > 1000000);
    }

    void testFlight()
    {
        TravelClock clock;
        clock.walkSpeed = 7.0f;

        const auto flights = [](uint16_t from, uint16_t to) -> uint32_t
        {
            if (from == 1 && to == 2)
                return 90000;
            if (from == 3 && to == 2)
                return 20000;
            return NoFlight;
        };

        // 15 s to the flight master, 90 s in the air, 5 s at the end, against 180 s
        const std::vector<FlightStop> starts = { { 1, 105.0f } };
        const std::vector<FlightStop> ends = { { 2, 35.0f } };
        FlightChoice choice = chooseFlight(clock, 1260.0f, starts, ends, 0, flights);
        CHECK(choice.isFaster && choice.from == 1 && choice.to == 2);
        CHECK(choice.time == 110000 && choice.groundTime == 180000);

        // it is quicker on foot
        CHECK(!chooseFlight(clock, 700.0f, starts, ends, 0, flights).isFaster);

        // the nearest flight master is not always the right one
        const std::vector<FlightStop> both = { { 1, 105.0f }, { 3, 210.0f } };
        choice = chooseFlight(clock, 1260.0f, both, ends, 0, flights);
        CHECK(choice.isFaster && choice.from == 3 && choice.time == 55000);

        // no such flight (not known to the bot, not paid), nobody there, the same node
        CHECK(!chooseFlight(clock, 9000.0f, starts, std::vector<FlightStop>{ { 7, 10.0f } }, 0, flights).isFaster);
        CHECK(!chooseFlight(clock, 9000.0f, std::vector<FlightStop>{}, ends, 0, flights).isFaster);
        CHECK(!chooseFlight(clock, 9000.0f, starts, std::vector<FlightStop>{ { 1, 10.0f } }, 0, [](uint16_t, uint16_t) { return 1u; }).isFaster);

        // a mount makes the ground faster
        clock.rideSpeed = 14.0f;
        clock.mountTime = 3000;
        CHECK(!chooseFlight(clock, 1260.0f, starts, ends, 0, flights).isFaster);

        // the gain has to be worth it
        clock.rideSpeed = 0.0f;
        clock.minGain = 80000;
        CHECK(!chooseFlight(clock, 1260.0f, starts, ends, 0, flights).isFaster);
    }

    void testWalking()
    {
        // straight on
        ProgressWatch watch;
        watch.start(3000.0f, 428000);
        Outcome outcome = run(watch, 420000, [](uint32_t time)
        {
            const float way = static_cast<float>(time) * 0.007f;
            return std::pair(NavPoint{ way, 0.0f, 0.0f }, 3000.0f - way);
        });
        CHECK(outcome.last == WalkAdvice::GoOn);
        CHECK(outcome.steers == 0 && watch.getRecoveries() == 0);

        // around a hill: 25 s on new ground that lead away from the goal first
        watch.start(500.0f, 72000);
        outcome = run(watch, 90000, [](uint32_t time)
        {
            const float way = static_cast<float>(time) * 0.007f;
            const float off = way < 175.0f ? way : 175.0f;
            const float on = way < 175.0f ? 0.0f : way - 175.0f;
            return std::pair(NavPoint{ on, off, 0.0f }, std::hypot(500.0f - on, off));
        });
        CHECK(outcome.failure == WalkFailure::None);
        CHECK(outcome.avoids == 0 && outcome.retreats == 0);

        // slowly (a snare, a hill): a yard a second is still ahead
        watch.start(100.0f, 14000);
        outcome = run(watch, 60000, [](uint32_t time)
        {
            const float way = static_cast<float>(time) * 0.0015f;
            return std::pair(NavPoint{ way, 0.0f, 0.0f }, 100.0f - way);
        });
        CHECK(outcome.failure == WalkFailure::None);
    }

    void testStuck()
    {
        // it stands at a wall
        ProgressWatch watch;
        watch.start(300.0f, 43000);
        Outcome outcome = run(watch, 600000, [](uint32_t) { return std::pair(NavPoint{ 5.0f, 5.0f, 0.0f }, 300.0f); });
        CHECK(outcome.last == WalkAdvice::GiveUp);
        CHECK(outcome.failure == WalkFailure::Standing);
        CHECK(outcome.steers >= 1 && outcome.replans >= 1 && outcome.avoids >= 1);
        CHECK(outcome.time < 60000);

        // once given up it stays given up
        CHECK(watch.update({ 9.0f, 9.0f, 0.0f }, 10.0f, Look, Rules) == WalkAdvice::GiveUp);

        // to and fro between two places 40 yards apart: the 89 minutes of the report
        watch.start(300.0f, 43000);
        outcome = run(watch, 89 * 60000, [](uint32_t time)
        {
            const float phase = std::fmod(static_cast<float>(time) * 0.007f, 80.0f);
            const float x = phase < 40.0f ? phase : 80.0f - phase;
            return std::pair(NavPoint{ x, 0.0f, 0.0f }, 300.0f - x);
        });
        CHECK(outcome.failure == WalkFailure::Circling);
        CHECK(outcome.time < 120000);

        // to and fro on a few yards
        watch.start(300.0f, 43000);
        outcome = run(watch, 89 * 60000, [](uint32_t time)
        {
            const float x = (time / Look) % 2 == 0 ? 1.0f : 3.0f;
            return std::pair(NavPoint{ x, 1.0f, 0.0f }, 300.0f - x);
        });
        CHECK(outcome.failure == WalkFailure::Circling);
        CHECK(outcome.time < 60000);

        // in a circle of 30 yards
        watch.start(300.0f, 43000);
        outcome = run(watch, 89 * 60000, [](uint32_t time)
        {
            const float angle = static_cast<float>(time) * 0.007f / 30.0f;
            const NavPoint own{ std::cos(angle) * 30.0f, std::sin(angle) * 30.0f, 0.0f };
            return std::pair(own, std::hypot(300.0f - own.x, own.y));
        });
        CHECK(outcome.failure != WalkFailure::None);
        CHECK(outcome.time < 180000);

        // in a circle longer than what the trail holds: the time for the whole way ends it
        watch.start(1000.0f, 143000);
        outcome = run(watch, 89 * 60000, [](uint32_t time)
        {
            const float angle = static_cast<float>(time) * 0.007f / 120.0f;
            const NavPoint own{ std::cos(angle) * 120.0f, std::sin(angle) * 120.0f, 0.0f };
            return std::pair(own, std::hypot(1000.0f - own.x, own.y));
        });
        CHECK(outcome.failure != WalkFailure::None);
        CHECK(outcome.time <= 143000 * 4 + 120000);
    }

    void testFlying()
    {
        // 280 percent faster than 7 yards a second against a mount on the ground with 100 percent
        FlyClock epic{ 26.6f, 1500, 2000 };
        CHECK(!epic.isFaster(static_cast<uint32_t>(100.0f / 14.0f * 1000.0f), 100.0f, 30.0f));
        CHECK(epic.isFaster(static_cast<uint32_t>(600.0f / 14.0f * 1000.0f), 500.0f, 30.0f));
        CHECK(!FlyClock{}.isFaster(0xFFFFFFFFu, 100.0f, 30.0f));

        // flat ground: level, at the height it has
        const FlyLeg level = chooseLeg(130.0f, std::vector<float>(17, 100.0f), 15.0f, 30.0f, 120.0f);
        CHECK(!level.isRise && std::fabs(level.length - 120.0f) < 0.1f && std::fabs(level.height - 130.0f) < 0.1f);

        // nothing known ahead, or only where it is
        CHECK(chooseLeg(130.0f, {}, 15.0f, 30.0f, 120.0f).length == 0.0f);
        CHECK(chooseLeg(130.0f, { 100.0f }, 15.0f, 30.0f, 120.0f).length == 0.0f);

        // a wall in front of it: up first
        std::vector<float> wall(17, 100.0f);
        wall[1] = 300.0f;
        const FlyLeg up = chooseLeg(130.0f, wall, 15.0f, 30.0f, 120.0f);
        CHECK(up.isRise && std::fabs(up.height - 330.0f) < 0.1f);

        // over hills of all kinds it never comes near the ground, and gets to the end
        for (int kind = 0; kind < 200; ++kind)
        {
            const auto hill = [kind](float way)
            {
                return 100.0f + (kind % 20) * 10.0f * std::sin(way / (20.0f + kind)) + ((static_cast<int>(way) / 200) % 2 == 1 ? kind * 1.5f : 0.0f);
            };

            float at = 0.0f;
            float height = hill(0.0f) + 30.0f;
            int orders = 0;
            bool isSafe = true;
            while (at < 5000.0f && ++orders < 400)
            {
                std::vector<float> surface;
                for (float way = 0.0f; way <= 240.0f; way += 15.0f)
                    surface.push_back(hill(at + way));

                const FlyLeg leg = chooseLeg(height, surface, 15.0f, 30.0f, 120.0f);
                if (leg.isRise)
                {
                    isSafe &= leg.height > height;
                    height = leg.height;
                    continue;
                }

                for (float way = 0.0f; way <= leg.length; way += 15.0f)
                    isSafe &= height + (leg.height - height) * way / leg.length > hill(at + way) + 14.0f;
                at += leg.length;
                height = leg.height;
            }
            CHECK(isSafe);
            CHECK(at >= 5000.0f);
        }
    }

    void testBreath()
    {
        // 3 minutes of breath, 4.7 yards a second
        CHECK(!mustSurface(180000, 50.0f, 4.7f));
        CHECK(canDive(180000, 60.0f, 50.0f, 4.7f));
        CHECK(!canDive(180000, 60.0f, 400.0f, 4.7f));
        CHECK(mustSurface(15000, 1.0f, 4.7f));

        // one that dives because it may is not sent up again at once, and is up before it drowns
        for (float depth = 5.0f; depth < 300.0f; depth += 5.0f)
        {
            uint32_t breath = 180000;
            if (!canDive(breath, depth, depth, 4.7f))
                continue;

            breath -= static_cast<uint32_t>(depth / 4.7f * 1000.0f);
            CHECK(!mustSurface(breath, depth, 4.7f));
            while (!mustSurface(breath, depth, 4.7f))
                breath -= Look;
            CHECK(breath > static_cast<uint32_t>(depth / 4.7f * 1000.0f) + 10000);
        }

        // slowed down to nothing: up, not a division by zero
        CHECK(mustSurface(60000, 30.0f, 0.0f));
    }

    void testMovingGoal()
    {
        // ten minutes behind a leader that is as fast as the bot: nothing is wrong
        ProgressWatch behind;
        behind.start(10.0f, 1500);
        int advices = 0;
        for (uint32_t time = 0; time < 600000; time += Look)
        {
            const NavPoint own{ time * 0.007f, 0.0f, 0.0f };
            behind.follow(own, 10.0f);
            advices += behind.update(own, 10.0f, Look, Rules) != WalkAdvice::GoOn;
        }
        CHECK(advices == 0);
        CHECK(behind.getFailure() == WalkFailure::None);

        // the leader goes on, the bot stands at a fence: that is seen
        ProgressWatch fence;
        fence.start(10.0f, 1500);
        uint32_t givenUp = 0;
        for (uint32_t time = 0; time < 300000 && givenUp == 0; time += Look)
        {
            const NavPoint own{ 5.0f, 5.0f, 0.0f };
            const float remaining = 10.0f + time * 0.007f;
            fence.follow(own, remaining);
            if (fence.update(own, remaining, Look, Rules) == WalkAdvice::GiveUp)
                givenUp = time;
        }
        CHECK(givenUp > 20000 && givenUp < 90000);
        CHECK(fence.getFailure() == WalkFailure::Standing);
    }

    void testRecovery()
    {
        // a new plan for the same goal does not set back what was tried
        ProgressWatch watch;
        watch.start(300.0f, 43000);
        uint32_t time = 0;
        int plans = 0;
        for (; time < 3600000; time += Look)
        {
            const WalkAdvice advice = watch.update({ 5.0f, 5.0f, 0.0f }, 300.0f + static_cast<float>(plans), Look, Rules);
            if (advice == WalkAdvice::GiveUp)
                break;
            if (advice != WalkAdvice::GoOn)
                watch.restart(300.0f + static_cast<float>(++plans));
        }
        CHECK(time < 60000);
        CHECK(watch.getRecoveries() == Rules.maxRecoveries);

        // it gets free at the third try and walks on: a later stop has all tries again
        watch.start(1000.0f, 143000);
        for (time = 0; time < 11000; time += Look)
            watch.update({ 0.0f, 0.0f, 0.0f }, 1000.0f, Look, Rules);
        CHECK(watch.getRecoveries() == 2);
        for (float way = 0.0f; way < 150.0f; way += 2.8f)
            CHECK(watch.update({ way, 0.0f, 0.0f }, 1000.0f - way, Look, Rules) == WalkAdvice::GoOn);
        CHECK(watch.getRecoveries() == 0);
        CHECK(watch.hasSafePlace() && watch.getSafePlace().x > 130.0f);

        // an elevator that never comes: bounded as well
        watch.start(300.0f, 43000);
        int rides = 0;
        while (watch.fail(Rules) != WalkAdvice::GiveUp && rides < 100)
        {
            ++rides;
            watch.skip({ 0.0f, 0.0f, 0.0f });
        }
        CHECK(rides == Rules.maxRecoveries);

        // a fight of five minutes between two looks is no stop
        watch.start(300.0f, 43000);
        CHECK(watch.update({ 0.0f, 0.0f, 0.0f }, 300.0f, 1000, Rules) == WalkAdvice::GoOn);
        CHECK(watch.update({ 0.0f, 0.0f, 0.0f }, 300.0f, 300000, Rules) != WalkAdvice::GiveUp);
        CHECK(watch.getStall() <= 4000);

        // and neither is a wait at an elevator
        watch.start(300.0f, 43000);
        for (time = 0; time < 110000; time += Look)
            watch.skip({ 0.0f, 0.0f, 0.0f });
        CHECK(watch.update({ 0.0f, 0.0f, 0.0f }, 300.0f, Look, Rules) == WalkAdvice::GoOn);
    }

    void testFailedPlaces()
    {
        FailedPlaces places;
        const NavPoint cave{ 100.0f, 200.0f, 30.0f };
        uint32_t now = 5000;

        CHECK(!places.isClosed(0, cave, now));
        CHECK(places.add(0, cave, WalkFailure::NoRoute, now) == 60000);
        CHECK(places.isClosed(0, cave, now + 59999));
        CHECK(!places.isClosed(0, cave, now + 60000));

        // the same place a little to the side, not the floor above it and not another map
        CHECK(places.isClosed(0, { 108.0f, 205.0f, 32.0f }, now + 1000));
        CHECK(!places.isClosed(0, { 100.0f, 200.0f, 60.0f }, now + 1000));
        CHECK(!places.isClosed(1, cave, now + 1000));

        // longer every time, but never for ever
        now += 60000;
        CHECK(places.add(0, cave, WalkFailure::Circling, now) == 120000);
        uint32_t pause = 0;
        for (int i = 0; i < 200; ++i)
            pause = places.add(0, cave, WalkFailure::Circling, now);
        CHECK(pause == 1800000);
        CHECK(places.size() == 1);

        // across the end of the ms counter
        FailedPlaces wrapped;
        wrapped.add(0, cave, WalkFailure::NoRoute, 0xFFFFFF00u);
        CHECK(wrapped.isClosed(0, cave, 1000));
        CHECK(!wrapped.isClosed(0, cave, 70000));

        places.remove(0, cave);
        CHECK(places.size() == 0 && !places.isClosed(0, cave, now));

        // it holds only so many, the oldest one goes
        for (uint32_t i = 0; i < 100; ++i)
            places.add(0, { static_cast<float>(i) * 100.0f, 0.0f, 0.0f }, WalkFailure::NoRoute, now + i);
        CHECK(places.size() == 16);
        CHECK(places.isClosed(0, { 9900.0f, 0.0f, 0.0f }, now + 200));
        CHECK(!places.isClosed(0, { 0.0f, 0.0f, 0.0f }, now + 200));
    }
}

int main()
{
    testMount();
    testFlight();
    testWalking();
    testStuck();
    testFlying();
    testBreath();
    testMovingGoal();
    testRecovery();
    testFailedPlaces();

    std::printf("%d checks, %d failed\n", checked, failed);
    return failed == 0 ? 0 : 1;
}
