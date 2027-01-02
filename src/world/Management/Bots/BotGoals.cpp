/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotGoals.hpp"

#include <algorithm>
#include <iterator>

namespace Bots
{
    namespace
    {
        constexpr float FullScore = 100.0f;
        constexpr float PerMinute = 1.5f;           // what a minute on the way counts against a goal
        constexpr float MaxTravelCost = 25.0f;
        constexpr float DangerCost = 30.0f;
        constexpr float FailureCost = 10.0f;        // for every time it has failed before
        constexpr float MinScore = 10.0f;           // below it the bot goes on with what it does

        constexpr uint32_t FirstPause = 120000;     // ms
        constexpr uint32_t LongestPause = 3600000;
    }

    std::string_view nameOf(GoalKind kind)
    {
        constexpr std::string_view Names[] = { "nothing", "repair", "empty its bags", "learn from a trainer", "buy a mount" };
        static_assert(std::size(Names) == static_cast<size_t>(GoalKind::Count));
        return Names[std::min(static_cast<size_t>(kind), std::size(Names) - 1)];
    }

    size_t GoalMemory::find(GoalKind kind, uint32_t target) const
    {
        size_t index = 0;
        while (index < m_count && (m_goals[index].kind != kind || m_goals[index].target != target))
            ++index;

        return index;
    }

    uint32_t GoalMemory::fail(GoalKind kind, uint32_t target, GoalFailure failure, uint32_t evidence, uint32_t now)
    {
        size_t index = find(kind, target);
        if (index == m_count)
        {
            if (m_count < MaxGoals)
            {
                ++m_count;
            }
            else
            {
                index = 0;
                for (size_t i = 1; i < m_count; ++i)
                {
                    if (now - m_goals[i].failedAt > now - m_goals[index].failedAt)
                        index = i;
                }
            }
            m_goals[index] = Entry{};
        }

        Entry& entry = m_goals[index];
        entry.kind = kind;
        entry.target = target;
        entry.failure = failure;
        entry.evidence = evidence;
        entry.failedAt = now;
        entry.pause = entry.pause == 0 ? FirstPause : std::min(entry.pause * 2, LongestPause);
        if (entry.failures != UINT8_MAX)
            ++entry.failures;

        return failure == GoalFailure::Permanent ? 0 : entry.pause;
    }

    void GoalMemory::succeed(GoalKind kind, uint32_t target)
    {
        const size_t index = find(kind, target);
        if (index == m_count)
            return;

        m_goals[index] = m_goals[--m_count];
        m_goals[m_count] = Entry{};
    }

    bool GoalMemory::isClosed(GoalKind kind, uint32_t target, uint32_t evidence, uint32_t now) const
    {
        const size_t index = find(kind, target);
        if (index == m_count || m_goals[index].evidence != evidence)
            return false;

        return m_goals[index].failure == GoalFailure::Permanent || now - m_goals[index].failedAt < m_goals[index].pause;
    }

    uint32_t GoalMemory::getFailures(GoalKind kind, uint32_t target) const
    {
        const size_t index = find(kind, target);
        return index == m_count ? 0 : m_goals[index].failures;
    }

    float scoreOf(GoalOffer const& offer, uint32_t failures)
    {
        const auto part = [](float value) { return std::clamp(value, 0.0f, 1.0f); };

        const float worth = FullScore * part(offer.benefit) * part(offer.urgency) * part(offer.chance) * part(offer.preference);
        const float travel = std::min(static_cast<float>(offer.travelTime) / 60000.0f * PerMinute, MaxTravelCost);
        return worth - travel - part(offer.danger) * DangerCost - static_cast<float>(failures) * FailureCost;
    }

    GoalChoice chooseGoal(std::span<GoalOffer const> offers, GoalMemory const& memory, uint32_t evidence, uint32_t now)
    {
        GoalChoice choice;
        for (size_t i = 0; i < offers.size(); ++i)
        {
            GoalOffer const& offer = offers[i];
            if (!offer.isPossible || memory.isClosed(offer.kind, offer.target, evidence, now))
                continue;

            const float score = scoreOf(offer, memory.getFailures(offer.kind, offer.target));
            if (score >= MinScore && (choice.index == SIZE_MAX || score > choice.score))
            {
                choice.index = i;
                choice.score = score;
            }
        }

        return choice;
    }

    bool ActivityWatch::update(uint32_t activity, uint64_t marker, uint32_t elapsed, uint32_t limit)
    {
        if (!m_hasStarted || activity != m_activity || marker != m_marker)
        {
            m_hasStarted = true;
            m_activity = activity;
            m_marker = marker;
            m_idle = 0;
            return false;
        }

        m_idle += elapsed;
        if (limit == 0 || m_idle < limit)
            return false;

        m_idle = 0;
        return true;
    }
}
