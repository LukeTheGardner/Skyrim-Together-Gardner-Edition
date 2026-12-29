#pragma once

#include <Gardner/SessionBoundary.h>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace Gardner
{
// Local runtime identifiers only. Do not serialize a handle or put it on the wire.
struct RecentDrop
{
    using Clock = std::chrono::steady_clock;
    // What the game knows about the thing at this moment. Missing is no proof that somebody has it. Outdoors a place far away is
    // put away and loaded again.
    enum class State : uint8_t { Here, Loading, Elsewhere, Missing };
    SessionBoundary::Stamp Session{};
    Clock::time_point Created{};
    uint32_t Handle{}, Reference{}, Base{}, Cell{};

    bool Awaiting(SessionBoundary::Stamp aSession, Clock::time_point aNow, uint32_t aCell) const noexcept
    {
        return Handle && !Reference && Base && Cell && aCell == Cell && aSession == Session &&
               aNow >= Created && aNow - Created <= std::chrono::seconds(2);
    }

    bool Matches(SessionBoundary::Stamp aSession, Clock::time_point aNow, uint32_t aHandle, uint32_t aReference,
                 uint32_t aBase, uint32_t aCell, float aDistanceSquared) const noexcept
    {
        return Handle && Reference && Base && Cell && Session == aSession && Created <= aNow &&
               aNow - Created <= std::chrono::seconds(120) && aHandle == Handle && Reference == aReference &&
               Base == aBase && Cell == aCell && std::isfinite(aDistanceSquared) &&
               aDistanceSquared >= 0.f && aDistanceSquared <= 2048.f * 2048.f;
    }
};
}
