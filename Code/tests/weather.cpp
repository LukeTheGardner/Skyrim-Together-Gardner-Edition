#include <catch2/catch.hpp>
#include <Gardner/Weather.h>
#include <limits>

using Gardner::ChosenWeather;
using Gardner::HeldWeather;
using Gardner::SpellWeather;
using Gardner::StoryWeather;

namespace
{
constexpr uint32_t moon = 0x10FEF8, rain = 0xC821F, grotto = 0x1B7C4, meadow = 0x3C;
constexpr double frame = 1. / 32.; // adds up without a rest

HeldWeather Held(uint32_t aWeather = moon)
{
    return {aWeather};
}

// How many frames with another weather it takes until nobody counts on this one any more
int Outlasts(HeldWeather& aWeather, double aFrame)
{
    int frames = 0;
    for (; aWeather.Id && frames < 1000; ++frames)
        aWeather.Watch(rain, grotto, aFrame);
    return frames;
}
}

TEST_CASE("A weather is held as long as the sky shows it", "[weather]")
{
    auto weather = Held();
    for (int i = 0; i < 32 * 3600; ++i)
        weather.Watch(moon, grotto, frame);
    REQUIRE(weather.Id == moon);
}

TEST_CASE("Another weather in the sky ends it after two seconds", "[weather]")
{
    auto weather = Held();
    REQUIRE(Outlasts(weather, frame) == 64);
    REQUIRE(weather.Id == 0);

    // It may take a moment until the sky shows it, and it may flicker.
    weather = Held();
    for (int i = 0; i < 100; ++i)
    {
        for (int j = 0; j < 60; ++j)
            weather.Watch(i % 2 ? rain : 0, grotto, frame);
        weather.Watch(moon, grotto, frame);
    }
    REQUIRE(weather.Id == moon);
}

TEST_CASE("A long frame says little about the sky", "[weather]")
{
    auto weather = Held();
    const int frames = Outlasts(weather, 30.);
    REQUIRE((frames >= 20 && frames <= 21));
    REQUIRE(weather.Id == 0);
}

TEST_CASE("It ends behind the next door", "[weather]")
{
    auto weather = Held();
    weather.Watch(moon, 0, frame); // the place is not known yet
    weather.Watch(moon, grotto, frame);
    weather.Watch(moon, 0, frame);
    REQUIRE(weather.Id == moon);
    weather.Watch(moon, meadow, frame);
    REQUIRE(weather.Id == 0);

    // The next one counts where it begins.
    weather = Held(rain);
    weather.Watch(rain, meadow, frame);
    REQUIRE(weather.Id == rain);
}

TEST_CASE("A sky that the game takes back at once every time stays its own", "[weather]")
{
    ChosenWeather weather;
    for (int i = 0; i < 100; ++i)
    {
        // One by chance now and then, however often the same one comes
        REQUIRE_FALSE(weather.Insists(moon, meadow));
        weather.Frames += 4;
    }
    REQUIRE((weather.Id == moon && weather.Place == meadow));

    for (int i = 0; i < 4; ++i)
    {
        REQUIRE_FALSE(weather.Insists(i % 2 ? moon : rain, grotto));
        weather.Frames += 3;
    }
    REQUIRE(weather.Insists(rain, grotto));
    REQUIRE((weather.Id == rain && weather.Place == grotto));
}

TEST_CASE("The weather of another player's spell is over with the spell", "[weather]")
{
    SpellWeather storm;
    storm.Cast(0xFF000800, 10.);
    storm.Hold(rain);
    for (int i = 0; i < 32 * 15 - 1; ++i)
        REQUIRE_FALSE(storm.Overdue(rain, true, frame));
    REQUIRE(storm.Overdue(rain, true, frame));
    REQUIRE_FALSE(storm.Overdue(rain, true, frame));

    // Or soon after the copy of that player is gone
    storm = {};
    storm.Cast(0xFF000800, 46800.);
    storm.Hold(rain);
    REQUIRE_FALSE(storm.Overdue(rain, true, 60.));
    REQUIRE_FALSE(storm.Overdue(rain, false, 4.));
    REQUIRE(storm.Overdue(rain, false, 1.));

    // Only once the sky is seen again, and only if it still shows it
    storm = {};
    storm.Cast(0xFF000800, 10.);
    storm.Hold(rain);
    REQUIRE_FALSE(storm.Overdue(0, true, 60.));
    REQUIRE(storm.Overdue(rain, true, frame));
    storm.Cast(0xFF000800, 10.);
    storm.Hold(rain);
    REQUIRE_FALSE(storm.Overdue(moon, true, 60.));
    REQUIRE_FALSE(storm.Overdue(rain, true, frame));
}

TEST_CASE("A weather that came without another player's spell is none of its business", "[weather]")
{
    SpellWeather storm;
    storm.Hold(moon);
    REQUIRE_FALSE(storm.Overdue(moon, true, 60.));

    // The spell did nothing in this place, and something else happened later.
    storm.Cast(0xFF000800, 60.);
    REQUIRE_FALSE(storm.Overdue(rain, true, 11.));
    storm.Hold(moon);
    REQUIRE_FALSE(storm.Overdue(moon, true, 60.));

    // The first one after the spell is its own, a second one is not.
    storm.Cast(0xFF000800, 60.);
    storm.Hold(rain);
    storm.Hold(moon);
    REQUIRE(storm.Id == rain);
    REQUIRE_FALSE(storm.Overdue(moon, true, 70.));

    // A shorter one does not cut the first one off.
    storm.Cast(0xFF000800, 60.);
    storm.Hold(rain);
    storm.Cast(0xFF000800, 1.);
    REQUIRE_FALSE(storm.Overdue(rain, true, 60.));
    REQUIRE(storm.Overdue(rain, true, 5.));
}

TEST_CASE("Only quests and places bring some weathers", "[weather]")
{
    for (const uint32_t weather : {0xD299Eu, 0xD9329u, 0x10199Fu, 0x105941u, 0x10C32Fu, 0x10D9ECu, 0x2019599u, 0x20195A0u})
        REQUIRE(StoryWeather(weather));
    // An ordinary one, those of shouts and of Auriel's bow, and none at all
    for (const uint32_t weather : {rain, 0x12F89u, 0xD4886u, 0x2006AECu, 0u, 0xFFFFFFFFu})
        REQUIRE_FALSE(StoryWeather(weather));
}

TEST_CASE("The lands and their weathers are in order", "[weather]")
{
    using Gardner::LandParts;
    REQUIRE(std::is_sorted(std::begin(LandParts), std::end(LandParts), [](const auto& a, const auto& b) { return std::tie(a.World, a.Y, a.X) < std::tie(b.World, b.Y, b.X); }));
    for (const auto& part : LandParts)
        REQUIRE(part.Kind < std::size(Gardner::LandWeathers));
    REQUIRE(Gardner::LandWeathers[0][0] == 0);
    for (const auto& kind : Gardner::LandWeathers)
        REQUIRE(kind[std::size(kind) - 1] == 0);

    // The middle of a world is land like that around it. The cell for what is always loaded names the same place and has nothing.
    for (const uint32_t world : {0x3Cu, 0x2000BB5u})
    {
        const auto middle = Gardner::WeathersOf(world, 2048.f, 2048.f);
        REQUIRE_FALSE(middle.empty());
        REQUIRE(Gardner::WeathersOf(world, -2048.f, 2048.f).data() == middle.data());
        REQUIRE(Gardner::WeathersOf(world, 6144.f, 2048.f).data() == middle.data());
    }
}

TEST_CASE("Snow falls on the mountain and not on the plains at its foot", "[weather]")
{
    constexpr uint32_t tamriel = 0x3C, snow = 0x4D7FB, clearPeak = 0x10A244, plainRain = 0x10A241, woodRain = 0xC8220, storm = 0xD4886;
    const auto at = [](uint32_t aWorld, float aX, float aY) { return Gardner::WeathersOf(aWorld, aX, aY); };
    // One step across an edge of the mountains, and the woods beyond them
    const auto plains = at(tamriel, 2510.f, -24570.f), peak = at(tamriel, 2510.f, -24580.f), woods = at(tamriel, 22000.f, -45000.f);
    REQUIRE(Gardner::Among(plains, plainRain));
    REQUIRE_FALSE(Gardner::Among(plains, snow));
    REQUIRE(peak.front() == snow);
    REQUIRE(Gardner::Among(woods, woodRain));

    REQUIRE_FALSE(Gardner::CountsHere(snow, plains, peak));
    REQUIRE_FALSE(Gardner::CountsHere(plainRain, peak, plains));
    REQUIRE_FALSE(Gardner::CountsHere(woodRain, plains, woods));
    REQUIRE(Gardner::CountsHere(snow, peak, peak));
    REQUIRE(Gardner::CountsHere(plainRain, plains, plains));
    REQUIRE(Gardner::CountsHere(clearPeak, peak, plains)); // fits here, wherever the leader is
    // No land has it, or the leader has brought it along.
    REQUIRE(Gardner::CountsHere(storm, plains, peak));
    REQUIRE(Gardner::CountsHere(snow, plains, plains));

    // Nothing is known of a room, a city, the open sea or somebody who is not here.
    const std::span<const uint32_t> none{};
    REQUIRE(at(0x1A26F, 20000.f, -8000.f).empty());
    REQUIRE(at(0, 0.f, 0.f).empty());
    REQUIRE(at(tamriel, 4e8f, 0.f).empty());
    REQUIRE(at(tamriel, std::numeric_limits<float>::quiet_NaN(), 0.f).empty());
    REQUIRE(Gardner::CountsHere(snow, none, peak));
    REQUIRE(Gardner::CountsHere(snow, none, none));
    REQUIRE_FALSE(Gardner::CountsHere(snow, plains, none));
    REQUIRE(Gardner::CountsHere(plainRain, plains, none));
    // Somebody has called it, also if nobody knows where they stand. The rain of the woods could just be theirs.
    REQUIRE(Gardner::CountsHere(storm, plains, none));
    REQUIRE(Gardner::CountsHere(0xD299Eu, peak, none));
    REQUIRE_FALSE(Gardner::CountsHere(woodRain, plains, none));
}
