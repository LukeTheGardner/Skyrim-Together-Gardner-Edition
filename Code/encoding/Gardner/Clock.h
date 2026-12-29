#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Gardner
{
// The server and a game count the time on their own. Three minutes of game time between them are nothing to correct.
constexpr float kClockDrift = 0.05f;

// Hours from one time of day to another. Negative if going on to it would take more than half a day.
[[nodiscard]] inline float ShorterWay(float aFrom, float aTo) noexcept
{
    const float way = std::fmod(aTo - aFrom, 24.f);
    if (way > 12.f)
        return way - 24.f;
    if (way <= -12.f)
        return way + 24.f;
    return std::isfinite(way) ? way : 0.f;
}

// Two clocks that agree but for that drift. Around midnight one of them is on the next day already.
[[nodiscard]] inline bool SameMoment(float aFirst, float aSecond, bool aSameDate) noexcept
{
    return std::abs(ShorterWay(aFirst, aSecond)) < kClockDrift && aSameDate == (std::abs(aFirst - aSecond) < 12.f);
}

// A game that loads, hangs or has lost its connection sends no movement. One that a menu pauses still does.
// Zero stands for a player who has not moved yet.
[[nodiscard]] constexpr uint64_t SilentFor(uint64_t aHeardAt, uint64_t aNow) noexcept
{
    return aHeardAt && aNow > aHeardAt ? aNow - aHeardAt : 0;
}

// Sleeping and waiting moves the time for everybody in a world. So everybody who is playing has to ask for it, and it
// moves no further than the shortest wait.
struct WaitVote
{
    uint32_t Ready{};
    uint32_t Required{};
    float Hours{24.f};

    // No hours stand for somebody who goes on playing. Returns whether the others have to wait for this player.
    bool Add(float aHours, uint64_t aSilence) noexcept
    {
        // Walking through a door is no consent. Only a game that hangs is silent for longer than any loading screen takes.
        if (aSilence > 60000)
            return false;
        ++Required;
        // Nobody knows whether the menu of a silent game is still open.
        if (!(aHours > 0.f) || aSilence > 2500)
            return true;
        ++Ready;
        Hours = std::min(Hours, aHours);
        return false;
    }

    // How far the time moves now. That nobody is left to ask does not mean that everybody agreed.
    [[nodiscard]] float Skip() const noexcept { return Ready && Ready == Required ? Hours : 0.f; }

    // Nobody has to hear how many are playing while none of them wants to wait.
    [[nodiscard]] bool DiffersFrom(const WaitVote& acOther) const noexcept
    {
        return Ready != acOther.Ready || (Ready && Required != acOther.Required);
    }
};
}
