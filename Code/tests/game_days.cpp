#include <Gardner/GameDays.h>
#include <catch2/catch.hpp>
#include <limits>

using Gardner::GameDays;

namespace
{
// What Skyrim does when its own clock runs again.
float Rebuilt(const GameDays& acDays, float aHour) noexcept
{
    return static_cast<float>(acDays.Midnights) + aHour / 24.f;
}
}

TEST_CASE("A shared clock keeps the midnights it passes", "[gardner.clock]")
{
    // Twelve in-game days at 20 times real speed, at 144 and at 60 frames a second.
    for (const float milliseconds : {7.f, 16.f})
    {
        const double step = milliseconds / 1000. * 20. / 3600.;
        double hour = 22.192;
        GameDays days{4, 4.9247f};
        bool forward = true, agrees = true;
        for (double elapsed = 0.; elapsed < 12. * 24.; elapsed += step)
        {
            hour += step;
            if (hour >= 24.)
                hour -= 24.;
            const double previous = days.Passed;
            days = GameDays::Follow(previous, static_cast<float>(hour));
            forward &= days.Passed >= previous;
            agrees &= std::abs(Rebuilt(days, static_cast<float>(hour)) - days.Passed) < 0.0001f;
        }
        REQUIRE(forward);
        REQUIRE(agrees);
        REQUIRE(days.Passed == Approx(16.9247).margin(0.001));
        REQUIRE(days.Midnights == 16);
    }
}

TEST_CASE("Joining another hour never turns a save's age back", "[gardner.clock]")
{
    for (int own = 0; own < 24; ++own)
    {
        for (int shared = 0; shared < 24; ++shared)
        {
            const float passed = 3.f + own / 24.f;
            const auto joined = GameDays::Follow(passed, static_cast<float>(shared));
            REQUIRE(joined.Passed >= passed);
            REQUIRE(joined.Passed - passed <= 0.5001f);
            // The native clock can step back by less than the difference between the two hours, never by days.
            REQUIRE(passed - Rebuilt(joined, static_cast<float>(shared)) <= 0.5001f);
        }
    }
    // The state of a real save shortly after an online midnight. It used to fall back by almost a day.
    const auto after = GameDays::Follow(0.9767f, 0.1077f);
    REQUIRE(after.Midnights == 1);
    REQUIRE(after.Passed == Approx(1.0045).margin(0.0001));
}

TEST_CASE("A save ahead of the shared hour ages at half speed until both agree", "[gardner.clock]")
{
    // Eleven hours ahead, at 144 frames a second and 20 times real speed, for a young and an old save.
    for (const double start : {3., 900.})
    {
        const float step = 0.007f * 20.f / 3600.f;
        double hour = 9., age = start + 20. / 24.;
        const double first = age;
        uint32_t midnights = 0;
        double met = 0.;
        bool forward = true;
        for (double elapsed = 0.; elapsed < 30.; elapsed += step)
        {
            hour = std::fmod(hour + step, 24.);
            const auto days = GameDays::Advance(age, step, static_cast<float>(hour));
            forward &= days.Passed > age;
            age = days.Passed;
            midnights = days.Midnights;
            if (!met && std::abs(midnights + hour / 24. - age) < 1e-6)
                met = elapsed;
        }
        REQUIRE(forward);
        REQUIRE(met == Approx(22.).margin(0.01));
        // Thirty hours after nine in the morning. The day began with midnight number one.
        REQUIRE(age == Approx(start + 39. / 24.).margin(0.001));
        REQUIRE(midnights == start + 1.);
        REQUIRE(age > first);
    }
    REQUIRE(GameDays::Advance(4., -3.f, 0.f).Passed == 4.);
}

TEST_CASE("Only a lead that a session can leave behind is taken from a save", "[gardner.clock]")
{
    using Gardner::GameLead;
    // An ordinary save, young and old. The age is only as exact as its number.
    for (const uint32_t midnights : {0u, 4u, 365u, 9000u})
    {
        for (float hour = 0.f; hour < 24.f; hour += 0.37f)
            REQUIRE(GameLead::Saved(static_cast<float>(midnights + hour / 24.), midnights, hour).Days == 0.);
    }
    // Every hour that somebody can come to. The new hour is at most half a day behind.
    for (int own = 0; own < 24; ++own)
    {
        for (int shared = 0; shared < 24; ++shared)
        {
            const auto joined = GameDays::Follow(40. + own / 24., static_cast<float>(shared));
            const double lead = GameLead::Of(joined.Passed, joined.Midnights, static_cast<float>(shared)).Days;
            REQUIRE(GameLead::Saved(static_cast<float>(joined.Passed), joined.Midnights, static_cast<float>(shared)).Days == Approx(lead).margin(0.0001));
        }
    }
    // Skyrim makes these anew by itself, whatever has caused them. The second one is a new game at eight in the morning.
    REQUIRE(GameLead::Saved(5.6, 4, 2.f).Days == 0.);
    REQUIRE(GameLead::Saved(1., 0, 8.f).Days == 0.);
    REQUIRE(GameLead::Saved(3., 4, 8.f).Days == 0.);
    REQUIRE(GameLead::Saved(std::numeric_limits<double>::quiet_NaN(), 4, 8.f).Days == 0.);
    REQUIRE(GameLead::Saved(5., 4, std::numeric_limits<float>::quiet_NaN()).Days == 0.);
}

TEST_CASE("Small clock corrections and bad values do not add days", "[gardner.clock]")
{
    // A server correction can move the hour back across midnight and over it again.
    auto days = GameDays::Follow(5.001f, 23.95f);
    REQUIRE(days.Midnights == 4);
    REQUIRE(days.Passed == 5.001f);
    days = GameDays::Follow(days.Passed, 0.01f);
    REQUIRE(days.Midnights == 5);
    REQUIRE(days.Passed == 5.001f);

    REQUIRE(GameDays::Follow(0.f, 0.f).Midnights == 0);
    REQUIRE(GameDays::Follow(0.f, 23.9f).Midnights == 0);
    REQUIRE(GameDays::Follow(-3.f, 6.f).Passed == 0.25f);
    REQUIRE(GameDays::Follow(std::numeric_limits<float>::quiet_NaN(), 6.f).Passed == 0.25f);
    REQUIRE(GameDays::Follow(2.f, std::numeric_limits<float>::quiet_NaN()).Passed == 2.f);
}
