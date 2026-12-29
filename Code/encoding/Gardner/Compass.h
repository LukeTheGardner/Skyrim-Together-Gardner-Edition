#pragma once

#include <Gardner/GeneratedNorth.h>
#include <Gardner/MapPlaces.h>
#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>

namespace Gardner::PartyMap
{
// Gold for the first friend and cyan for the second one, the same on the map and on the compass. Red belongs to the enemies, who are
// plain dots on the compass. A friend has a white rim there.
inline constexpr uint32_t FriendColors[] = {0xF5B400, 0x2EC4F0};

// The direction that the compass of this place calls north, in radians, clockwise from the top of the map
inline float NorthOf(uint32_t aPlace) noexcept
{
    const auto* mark = std::lower_bound(std::begin(NorthMarks), std::end(NorthMarks), aPlace, [](const NorthMark& a, uint32_t b) { return a.Place < b; });
    return mark != std::end(NorthMarks) && mark->Place == aPlace ? mark->Degrees * 0.01745329252f : 0.f;
}

// A room or a land with a position in it
struct Stand
{
    uint32_t Place{};
    bool Inside{};
    float X{}, Y{}, Z{};
};

// Where a friend is, as the compass of this place would have it. Nothing if no straight line leads there or they are right here.
inline std::optional<float> Heading(const Stand& acHere, const Stand& acThere) noexcept
{
    float x = acThere.X - acHere.X, y = acThere.Y - acHere.Y, north = NorthOf(acHere.Place);
    if (acHere.Place != acThere.Place || acHere.Inside != acThere.Inside)
    {
        if (acHere.Inside || acThere.Inside || !Beside(acHere.Place) || !Beside(acThere.Place))
            return std::nullopt;
        const auto here = OnMap(acHere.Place, acHere.X, acHere.Y, acHere.Z), there = OnMap(acThere.Place, acThere.X, acThere.Y, acThere.Z);
        if (!here || !there || here->Land != there->Land)
            return std::nullopt;
        x = there->X - here->X;
        y = there->Y - here->Y;
        // A cavern can lie turned in its own coordinates. The compass there makes up for it, and this way was taken on the map.
        north = NorthOf(here->Land);
    }
    if (!(std::hypot(x, y) >= 100.f))
        return std::nullopt;
    return Bearing(x, y, north);
}

// Skyrim's compass is a long strip with all directions on it behind a small window. These are its own numbers: where the strip lies
// for north and after a full turn, where it lies now, and how wide the window is.
struct Strip
{
    double North{}, Turn{}, Now{}, Window{};

    [[nodiscard]] bool Valid() const noexcept
    {
        const double turn = std::abs(Turn - North);
        return turn > 100. && turn < 20000. && Window > 20. && Window < turn && std::abs(Now) < 40000.;
    }

    // The place on the strip for a direction. What lies behind the player stays at the nearer edge of the window, like a quest.
    [[nodiscard]] double Place(float aHeading) const noexcept
    {
        constexpr double cTurn = 6.283185307179586;
        const double ahead = (Now - North) / (Turn - North) * cTurn;
        const double reach = Window * .5 - 7.;
        return -Now + std::clamp(std::remainder(aHeading - ahead, cTurn) / cTurn * std::abs(Turn - North), -reach, reach);
    }
};
}
