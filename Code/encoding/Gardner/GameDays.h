#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Gardner
{
// Skyrim counts the midnights of a save and rebuilds GameDaysPassed from that count and the hour as soon
// as its own clock runs. A shared hour has to count the midnights it passes too. Otherwise each of them is
// lost again afterwards, and whatever was dated in between (a crime, a restock, a respawn) lies in the future.
struct GameDays
{
    uint32_t Midnights{};
    // Exact. A single fast frame is too short to move the float Skyrim keeps for an older save.
    double Passed{};

    // Follow the shared hour with the nearest whole day. A save's age never steps back.
    [[nodiscard]] static GameDays Follow(double aPassed, float aHour) noexcept
    {
        const double passed = std::isfinite(aPassed) ? std::max(aPassed, 0.) : 0.;
        const double day = std::isfinite(aHour) ? std::clamp(aHour, 0.f, 24.f) / 24. : 0.;
        const double whole = std::max(std::round(passed - day), 0.);
        return {static_cast<uint32_t>(whole), std::max(passed, whole + day)};
    }

    // Scripts end a beast form or restock a shop on this age, so it must not stand still either. A save
    // ahead of the shared hour goes on at half speed until that hour has caught up.
    [[nodiscard]] static GameDays Advance(double aPassed, float aHours, float aHour) noexcept
    {
        return Follow(aPassed + std::max(aHours, 0.f) / 48., aHour);
    }
};

// Skyrim's own clock would turn back a save that is ahead of its hour. This is what has to be added to its age.
struct GameLead
{
    double Days{};
    double Clock{}; // midnights and hour when it was looked at last

    [[nodiscard]] static GameLead Of(double aPassed, uint32_t aMidnights, float aHour) noexcept
    {
        const double clock = aMidnights + aHour / 24.;
        return {std::max(aPassed - clock, 0.), clock};
    }

    // The same for a save that has just been loaded. A session never lets it grow beyond half a day, so anything more is not from
    // one, and less than a minute is only the rounding of the age.
    [[nodiscard]] static GameLead Saved(double aPassed, uint32_t aMidnights, float aHour) noexcept
    {
        constexpr double cMinute = 1. / 1440.;
        const GameLead lead = Of(aPassed, aMidnights, aHour);
        return lead.Days > cMinute && lead.Days < 0.5 + cMinute ? lead : GameLead{0., lead.Clock};
    }

    // The age after that clock has moved. Half speed as above, but the hours of a wait count in full.
    [[nodiscard]] double Follow(uint32_t aMidnights, float aHour, bool aWaiting) noexcept
    {
        const double clock = aMidnights + aHour / 24.;
        if (!aWaiting)
            Days = std::max(Days - std::max(clock - Clock, 0.) / 2., 0.);
        Clock = clock;
        return clock + Days;
    }
};
}
