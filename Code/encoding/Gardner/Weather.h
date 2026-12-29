#pragma once

#include <Gardner/GeneratedWeather.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <span>
#include <tuple>
#include <utility>

namespace Gardner
{
// The weather that a script of a player's own game holds: for a quest, a scene or a shout. The party's weather waits as
// long. Nobody says when it is over, so the sky has to show it.
struct HeldWeather
{
    uint32_t Id{};
    uint32_t Place{}; // the world or the interior around the player when it was first seen
    double Left{2.};  // seconds until it is over while the sky shows something else

    void Watch(uint32_t aShown, uint32_t aPlace, double aDelta) noexcept
    {
        if (!Place)
            Place = aPlace;
        // One long frame says nothing about the sky, and there are some around a loading screen.
        Left = aShown == Id ? 2. : Left - std::min(aDelta, 0.1);
        // Some scripts never let go of a weather. Nobody shall miss the party's weather for good, so it counts only up to a door.
        if (Left <= 0. || (aPlace && aPlace != Place))
            Id = 0;
    }
};

// What this game brought by itself while it was showing the party's weather. That one is only set and not held, because a save
// would keep it, so the game may change it at any time.
struct ChosenWeather
{
    uint32_t Id{};
    uint32_t Place{};
    uint32_t Times{};  // in a row
    uint32_t Frames{}; // since the party's weather was set again

    // True once the game took its sky back at once every time. Something in it may hold that weather, perhaps since before the
    // save was loaded, and the sky must not flicker for good.
    bool Insists(uint32_t aShown, uint32_t aPlace) noexcept
    {
        Times = Frames <= 3 ? Times + 1 : 1;
        Id = aShown;
        Place = aPlace;
        Frames = 0;
        return Times >= 5;
    }
};

// The weather of another player's spell. A script on their copy holds it, and its end can get lost together with that copy.
struct SpellWeather
{
    uint32_t Caster{};
    uint32_t Id{};
    double Left{}; // seconds until it has to be over
    double Wait{}; // seconds in which the script may still begin

    void Cast(uint32_t aCaster, double aSeconds) noexcept
    {
        Caster = aCaster;
        Left = std::max(Left, aSeconds + 5.);
        Wait = 10.;
    }

    // Only the first weather after the spell belongs to it. Any other is held by a script of this player's own game.
    void Hold(uint32_t aId) noexcept
    {
        if (std::exchange(Wait, 0.) > 0.)
            Id = aId;
    }

    // True once, if the sky still shows it when it has to be over
    bool Overdue(uint32_t aShown, bool aCasterIsHere, double aDelta) noexcept
    {
        if (!aCasterIsHere)
            Left = std::min(Left, 5.);
        Left -= aDelta;
        Wait -= aDelta;
        return aShown && Left <= 0. && std::exchange(Id, 0) == aShown;
    }
};

// Weathers that no climate and no region of the game brings. Only its quests and a few places do, and they hold them.
inline bool StoryWeather(uint32_t aWeather) noexcept
{
    static constexpr uint32_t weathers[] = {0xD299E, 0xD9329, 0x10199F, 0x105941, 0x10C32F, 0x10D9EC, 0x2019599, 0x20195A0};
    return std::binary_search(std::begin(weathers), std::end(weathers), aWeather);
}

// The weathers that the game brings to this place by itself, the most common one first. Nothing where its data says nothing.
inline std::span<const uint32_t> WeathersOf(uint32_t aWorld, float aX, float aY) noexcept
{
    constexpr float cCell = 4096.f, cEdge = 1000.f * cCell; // no land reaches that far
    if (!(std::abs(aX) < cEdge && std::abs(aY) < cEdge))
        return {};
    const LandPart here{aWorld, static_cast<int16_t>(std::floor(aY / cCell)), static_cast<int16_t>(std::floor(aX / cCell))};
    const auto* next = std::upper_bound(std::begin(LandParts), std::end(LandParts), here, [](const LandPart& acLeft, const LandPart& acRight)
    { return std::tie(acLeft.World, acLeft.Y, acLeft.X) < std::tie(acRight.World, acRight.Y, acRight.X); });
    if (next == std::begin(LandParts) || next[-1].World != aWorld)
        return {};
    const auto& kind = LandWeathers[next[-1].Kind];
    return {std::begin(kind), std::find(std::begin(kind), std::end(kind), 0u)};
}

inline bool Among(std::span<const uint32_t> aWeathers, uint32_t aWeather) noexcept
{
    return std::find(aWeathers.begin(), aWeathers.end(), aWeather) != aWeathers.end();
}

// Whether the leader's weather counts here as well. What only the land around the leader knows stays there, like the snow of a
// mountain with green woods at its foot. What neither land knows was brought by a shout or a quest, and the whole party sees it.
// Nobody knows the land of a leader whose body is still loading. What no land at all has was brought all the same.
inline bool CountsHere(uint32_t aWeather, std::span<const uint32_t> aHere, std::span<const uint32_t> aThere) noexcept
{
    const auto lacksIt = [aWeather](const auto& acKind) { return !Among(acKind, aWeather); };
    return aHere.empty() || Among(aHere, aWeather) ||
           (aThere.empty() ? std::all_of(std::begin(LandWeathers), std::end(LandWeathers), lacksIt) : lacksIt(aThere));
}
}
