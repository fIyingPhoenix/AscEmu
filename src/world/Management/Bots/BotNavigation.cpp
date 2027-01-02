/*
Copyright (c) 2014-2026 AscEmu Team <http://www.ascemu.org>
This file is released under the MIT license. See README-MIT for more information.
*/

#include "BotNavigation.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

using namespace Bots;

namespace
{
    constexpr float AheadStep = 5.0f;           // yards less to go that count as getting ahead
    constexpr float FarAhead = 100.0f;          // ... after which what was tried before is forgotten
    constexpr float CellSize = 6.0f;            // yards, a place on the trail
    constexpr float StandingRange = 0.5f;       // yards between two looks in which a bot stands
    constexpr uint32_t CellTime = 2000;         // ms to cross one, longer is no way around something
    constexpr uint32_t DetourPart = 6;          // time on new ground counts for a sixth
    constexpr uint32_t MaxElapsed = 3000;       // ms, more between two looks was a pause
    constexpr uint32_t LimitFactor = 4;         // times what the way should take
    constexpr uint32_t LimitBase = 120000;      // ms on top of it

    constexpr float SamePlace = 15.0f;          // yards
    constexpr uint32_t FirstPause = 60000;      // ms until a place is tried again
    constexpr uint32_t LongestPause = 1800000;
    constexpr uint32_t Forget = 3600000;        // ms after its pause a failure counts no more

    int16_t cellOf(float place)
    {
        return std::isfinite(place) ? static_cast<int16_t>(std::clamp(std::floor(place / CellSize), -32000.0f, 32000.0f)) : 0;
    }

    float flatDistance(NavPoint const& left, NavPoint const& right)
    {
        return std::hypot(left.x - right.x, left.y - right.y);
    }

    float distance(NavPoint const& left, NavPoint const& right)
    {
        return std::hypot(left.x - right.x, left.y - right.y, left.z - right.z);
    }

    uint32_t timeFor(float length, float speed)
    {
        if (speed <= 0.0f || !std::isfinite(length))
            return NoFlight / 4;

        const double time = static_cast<double>(std::max(length, 0.0f)) * 1000.0 / speed;
        return static_cast<uint32_t>(std::min(time, static_cast<double>(NoFlight / 4)));
    }
}

//////////////////////////////////////////////////////////////////////////////////////////
// Time

uint32_t TravelClock::walkTime(float length) const
{
    return timeFor(length, walkSpeed);
}

bool TravelClock::isRideFaster(float length) const
{
    if (rideSpeed <= 0.0f)
        return false;

    return static_cast<uint64_t>(mountTime) + timeFor(length, rideSpeed) + (mountTime != 0 ? minGain : 0) < walkTime(length);
}

uint32_t TravelClock::travelTime(float length) const
{
    return isRideFaster(length) ? mountTime + timeFor(length, rideSpeed) : walkTime(length);
}

//////////////////////////////////////////////////////////////////////////////////////////
// The flying mount

uint32_t FlyClock::flyTime(float distance, float height) const
{
    if (speed <= 0.0f)
        return std::numeric_limits<uint32_t>::max();

    return mountTime + static_cast<uint32_t>((std::max(distance, 0.0f) + std::max(height, 0.0f) * 2.0f) / speed * 1000.0f);
}

bool FlyClock::isFaster(uint32_t groundTime, float distance, float height) const
{
    return speed > 0.0f && static_cast<uint64_t>(flyTime(distance, height)) + minGain < groundTime;
}

FlyLeg Bots::chooseLeg(float ownHeight, std::vector<float> const& surface, float step, float clearance, float maxLength)
{
    FlyLeg leg;
    leg.height = ownHeight;
    if (surface.empty() || step <= 0.0f)
        return leg;

    const float needed = *std::max_element(surface.begin(), surface.end()) + clearance;
    const size_t steps = std::min(surface.size() - 1, static_cast<size_t>(std::max(maxLength / step, 1.0f)));
    if (steps == 0)
        return leg;

    for (size_t i = 0; i <= steps; ++i)
    {
        const float height = ownHeight + (needed - ownHeight) * static_cast<float>(i) / static_cast<float>(steps);
        if (height < surface[i] + clearance / 2.0f - 0.01f)
        {
            leg.isRise = true;
            leg.height = needed;
            return leg;
        }
    }

    leg.length = static_cast<float>(steps) * step;
    leg.height = needed;
    return leg;
}

//////////////////////////////////////////////////////////////////////////////////////////
// The breath

namespace
{
    constexpr uint32_t BreathReserve = 15000;   // ms of breath a bot still has when it is up
    constexpr uint32_t DiveTime = 20000;        // ms for what it does down there

    uint32_t swimTime(float way, float swimSpeed)
    {
        return static_cast<uint32_t>(std::max(way, 0.0f) / std::max(swimSpeed, 0.5f) * 1000.0f);
    }
}

bool Bots::mustSurface(uint32_t breathLeft, float depth, float swimSpeed)
{
    // (twice: it may have to go around something)
    return breathLeft < swimTime(depth, swimSpeed) * 2 + BreathReserve;
}

bool Bots::canDive(uint32_t breathLeft, float way, float depth, float swimSpeed)
{
    return breathLeft >= swimTime(way, swimSpeed) + DiveTime + swimTime(depth, swimSpeed) * 2 + BreathReserve;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Getting ahead

void ProgressWatch::start(float remaining, uint32_t expectedTime)
{
    *this = ProgressWatch{};
    m_best = remaining;
    m_recoveredAt = remaining;
    m_limit = static_cast<uint32_t>(std::min<uint64_t>(static_cast<uint64_t>(expectedTime) * LimitFactor + LimitBase, std::numeric_limits<uint32_t>::max()));
}

void ProgressWatch::restart(float remaining)
{
    // Only the measure of what is left changes. Were the time set back as well, a bot whose
    // way is looked for again and again would never be given up.
    m_recoveredAt += remaining - m_best;
    m_best = remaining;
    m_trailCount = 0;
    m_trailNext = 0;
}

void ProgressWatch::follow(NavPoint const& own, float remaining)
{
    // (after something that moves a walk may be as long as it likes)
    m_walked = 0;
    m_recoveredAt += remaining - m_best;
    m_best = remaining;
    if (!m_hasLast || distance(own, m_last) < StandingRange)
        return;

    m_stall = 0;
    m_detour = 0;
    m_circled = 0;
    m_stage = 0;
    m_trailCount = 0;
    m_trailNext = 0;
    m_safePlace = own;
    m_hasSafePlace = true;
}

void ProgressWatch::skip(NavPoint const& own)
{
    m_last = own;
    m_hasLast = true;
    m_stall = 0;
    m_circled = 0;
    m_stage = 0;
}

/// true: the bot is on ground it has not been on since it last got ahead
bool ProgressWatch::noteCell(NavPoint const& own, uint32_t elapsed)
{
    const Cell cell{ cellOf(own.x), cellOf(own.y), cellOf(own.z) };
    if (m_trailCount != 0 && cell == m_cell)
    {
        m_cellTime += elapsed;
        return m_isCellNew && m_cellTime < CellTime;
    }

    const auto end = m_trail.begin() + static_cast<std::ptrdiff_t>(m_trailCount);
    const bool isNew = std::find(m_trail.begin(), end, cell) == end;

    m_cell = cell;
    m_cellTime = 0;
    m_isCellNew = isNew;
    if (isNew)
    {
        m_trail[m_trailNext] = cell;
        m_trailNext = (m_trailNext + 1) % TrailLength;
        m_trailCount = std::min(m_trailCount + 1, TrailLength);
    }
    return isNew;
}

WalkAdvice ProgressWatch::recover(WalkAdvice advice, WatchRules const& rules)
{
    if (m_recoveries >= rules.maxRecoveries)
    {
        m_failure = m_circled * 2 > m_stall ? WalkFailure::Circling : WalkFailure::Standing;
        return WalkAdvice::GiveUp;
    }

    ++m_recoveries;
    m_recoveredAt = m_best;
    return advice;
}

WalkAdvice ProgressWatch::fail(WatchRules const& rules)
{
    return m_failure != WalkFailure::None ? WalkAdvice::GiveUp : recover(WalkAdvice::Avoid, rules);
}

WalkAdvice ProgressWatch::update(NavPoint const& own, float remaining, uint32_t elapsed, WatchRules const& rules)
{
    if (m_failure != WalkFailure::None)
        return WalkAdvice::GiveUp;

    elapsed = std::min(elapsed, MaxElapsed);
    m_walked += elapsed;
    if (m_walked > m_limit)
    {
        m_failure = WalkFailure::TooLong;
        return WalkAdvice::GiveUp;
    }

    const float moved = m_hasLast ? distance(own, m_last) : 0.0f;
    m_last = own;
    m_hasLast = true;

    if (remaining <= m_best - AheadStep)
    {
        m_best = remaining;
        m_stall = 0;
        m_detour = 0;
        m_circled = 0;
        m_stage = 0;
        m_trailCount = 0;
        m_trailNext = 0;
        m_safePlace = own;
        m_hasSafePlace = true;
        noteCell(own, 0);

        if (m_recoveries != 0 && m_recoveredAt - remaining >= FarAhead)
            m_recoveries = 0;

        return WalkAdvice::GoOn;
    }

    const bool isStanding = moved < StandingRange;
    const bool isNewGround = noteCell(own, elapsed);
    if (!isStanding && isNewGround)
    {
        // around something, perhaps
        m_detour += elapsed;
        m_stall += m_detour / DetourPart;
        m_circled += m_detour / DetourPart;
        m_detour %= DetourPart;
    }
    else
    {
        m_stall += elapsed;
        if (!isStanding)
            m_circled += elapsed;
    }

    if (m_stage < 1 && m_stall >= rules.steerAfter)
    {
        // costs nothing and is no recovery yet
        m_stage = 1;
        return WalkAdvice::Steer;
    }
    if (m_stage < 2 && m_stall >= rules.replanAfter)
    {
        m_stage = 2;
        return recover(WalkAdvice::Replan, rules);
    }
    if (m_stage < 3 && m_stall >= rules.avoidAfter)
    {
        m_stage = 3;
        return recover(WalkAdvice::Avoid, rules);
    }
    if (m_stall >= rules.retreatAfter)
    {
        const WalkAdvice advice = recover(m_hasSafePlace ? WalkAdvice::Retreat : WalkAdvice::Replan, rules);
        m_stage = 0;
        if (advice != WalkAdvice::GiveUp)
        {
            m_stall = 0;
            m_circled = 0;
        }
        return advice;
    }

    return WalkAdvice::GoOn;
}

//////////////////////////////////////////////////////////////////////////////////////////
// Places that were given up

size_t FailedPlaces::find(uint32_t mapId, NavPoint const& place) const
{
    for (size_t i = 0; i < m_count; ++i)
    {
        Entry const& entry = m_places[i];
        if (entry.mapId == mapId && flatDistance(entry.place, place) <= SamePlace && std::fabs(entry.place.z - place.z) <= SamePlace)
            return i;
    }

    return MaxPlaces;
}

uint32_t FailedPlaces::add(uint32_t mapId, NavPoint const& place, WalkFailure failure, uint32_t now)
{
    size_t index = find(mapId, place);
    if (index == MaxPlaces)
    {
        if (m_count < MaxPlaces)
        {
            index = m_count++;
        }
        else
        {
            // the one that failed longest ago
            index = 0;
            for (size_t i = 1; i < m_count; ++i)
            {
                if (now - m_places[i].failedAt > now - m_places[index].failedAt)
                    index = i;
            }
        }
        m_places[index] = Entry{};
        m_places[index].mapId = mapId;
        m_places[index].place = place;
    }

    Entry& entry = m_places[index];
    if (entry.failures != 0 && now - entry.failedAt > entry.pause + Forget)
        entry.failures = 0;

    entry.pause = entry.failures >= 5 ? LongestPause : std::min(FirstPause << entry.failures, LongestPause);
    entry.failures = static_cast<uint8_t>(std::min<uint32_t>(entry.failures + 1u, 100));
    entry.failedAt = now;
    m_lastFailure = failure;
    return entry.pause;
}

bool FailedPlaces::isClosed(uint32_t mapId, NavPoint const& place, uint32_t now) const
{
    const size_t index = find(mapId, place);
    return index != MaxPlaces && now - m_places[index].failedAt < m_places[index].pause;
}

void FailedPlaces::remove(uint32_t mapId, NavPoint const& place)
{
    const size_t index = find(mapId, place);
    if (index == MaxPlaces)
        return;

    m_places[index] = m_places[m_count - 1];
    --m_count;
}
