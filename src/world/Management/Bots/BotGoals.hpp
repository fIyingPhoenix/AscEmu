/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

//////////////////////////////////////////////////////////////////////////////////////////
// What a bot does next, and what it leaves alone because it did not work
//
// The rules only: no world, no clock, no random numbers. Whoever asks says what is possible
// and what the time is, so that the rules can be tested without a server.
//
// - chooseGoal() compares what a bot could do now. What it may not do is no choice at all, a
//   long way and a danger count against a goal, and so does every time it has failed before
// - GoalMemory keeps what has failed. The same goal is the same kind with the same target,
//   no matter how often it is planned anew. Every failure doubles the pause, and a goal that
//   cannot work is only tried again when something about the bot has changed
// - ActivityWatch notices that a bot is busy and gets nothing done

namespace Bots
{
    enum class GoalKind : uint8_t
    {
        None,
        Repair,         ///< its equipment is nearly broken
        EmptyBags,
        Train,          ///< a trainer has something for it that it can pay
        BuyMount,
        Count
    };

    std::string_view nameOf(GoalKind kind);

    /// one thing a bot could do. All parts but the time are between 0 and 1.
    struct GoalOffer
    {
        GoalKind kind = GoalKind::None;
        uint32_t target = 0;            // where or with whom, part of what has failed
        bool isPossible = false;        // everything it needs is there: money, level, a place
        float benefit = 0.0f;
        float urgency = 0.0f;
        float chance = 1.0f;            // that it works
        float preference = 1.0f;        // how much this bot likes it
        float danger = 0.0f;            // on the way or there
        uint32_t travelTime = 0;        // ms
    };

    enum class GoalFailure : uint8_t
    {
        Retry,          ///< may work later: nobody was there, no way was found
        Permanent       ///< does not work as long as the bot stays what it is
    };

    /// What has failed, and until when it is left alone. Holds a few, the oldest one goes.
    class GoalMemory
    {
    public:
        /// `evidence`: what the answer hangs on, such as the level of the bot. With another value
        /// the goal is open again. Returns the ms it is left alone for, 0: until then.
        uint32_t fail(GoalKind kind, uint32_t target, GoalFailure failure, uint32_t evidence, uint32_t now);
        void succeed(GoalKind kind, uint32_t target);

        [[nodiscard]] bool isClosed(GoalKind kind, uint32_t target, uint32_t evidence, uint32_t now) const;
        [[nodiscard]] uint32_t getFailures(GoalKind kind, uint32_t target) const;
        [[nodiscard]] size_t size() const { return m_count; }

    private:
        static constexpr size_t MaxGoals = 16;

        struct Entry
        {
            GoalKind kind = GoalKind::None;
            GoalFailure failure = GoalFailure::Retry;
            uint8_t failures = 0;
            uint32_t target = 0;
            uint32_t evidence = 0;
            uint32_t failedAt = 0;
            uint32_t pause = 0;         // ms
        };

        [[nodiscard]] size_t find(GoalKind kind, uint32_t target) const;

        std::array<Entry, MaxGoals> m_goals{};
        size_t m_count = 0;
    };

    /// what a goal is worth, below 0: nothing
    [[nodiscard]] float scoreOf(GoalOffer const& offer, uint32_t failures);

    struct GoalChoice
    {
        size_t index = SIZE_MAX;        // in the offers, SIZE_MAX: nothing is worth it
        float score = 0.0f;
    };

    [[nodiscard]] GoalChoice chooseGoal(std::span<GoalOffer const> offers, GoalMemory const& memory, uint32_t evidence, uint32_t now);

    /// A bot is busy with something. `marker` is what it has done of it: money, experience, yards
    /// that are left. As long as it changes all is well, no matter how long the whole takes.
    class ActivityWatch
    {
    public:
        /// One look. `elapsed`: ms since the last one. True: nothing was done for `limit` ms, said
        /// once, then it counts anew.
        bool update(uint32_t activity, uint64_t marker, uint32_t elapsed, uint32_t limit);

        [[nodiscard]] uint32_t getIdleTime() const { return m_idle; }

    private:
        uint32_t m_activity = 0;
        uint64_t m_marker = 0;
        uint32_t m_idle = 0;            // ms
        bool m_hasStarted = false;
    };

    /// the part of the state of a bot that belongs to its goals
    struct GoalState
    {
        GoalKind current = GoalKind::None;
        uint32_t target = 0;
        float score = 0.0f;
        uint32_t huntless = 0;          // ms without anything to hunt
        uint32_t kills = 0;             // creatures it has killed in this session, hunting alone
        GoalMemory memory;
        ActivityWatch watch;
    };
}
