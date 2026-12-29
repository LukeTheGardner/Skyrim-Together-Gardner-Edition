#include <Gardner/Clock.h>
#include <Gardner/GameDays.h>
#include <common/DateTime.h>
#include <catch2/catch.hpp>
#include <initializer_list>
#include <limits>

using namespace Gardner;

namespace
{
DateTime At(float aHour, uint32_t aDay, uint32_t aMonth = 7, uint32_t aYear = 201)
{
    TimeModel model;
    model.Time = aHour;
    model.Day = aDay;
    model.Month = aMonth;
    model.Year = aYear;
    return model;
}

bool Shows(const DateTime& acClock, float aHour, uint32_t aDay, uint32_t aMonth = 7, uint32_t aYear = 201)
{
    const auto& model = acClock.m_timeModel;
    return std::abs(model.Time - aHour) < 0.001f && model.Day == aDay && model.Month == aMonth && model.Year == aYear;
}
}

TEST_CASE("A clock is turned the shorter way", "[gardner.clock]")
{
    REQUIRE(ShorterWay(8.f, 20.f) == 12.f);
    REQUIRE(ShorterWay(20.f, 8.f) == 12.f);
    REQUIRE(ShorterWay(22.f, 3.f) == 5.f);
    REQUIRE(ShorterWay(3.f, 22.f) == -5.f);
    REQUIRE(ShorterWay(20.f, 9.f) == -11.f);
    REQUIRE(ShorterWay(0.f, 24.f) == 0.f);
    for (float from = 0.f; from < 24.f; from += 0.75f)
    {
        for (float to = 0.f; to < 24.f; to += 0.75f)
        {
            const float way = ShorterWay(from, to);
            REQUIRE(way > -12.f);
            REQUIRE(way <= 12.f);
            REQUIRE(std::fmod(from + way + 24.f, 24.f) == to);
        }
    }
    REQUIRE(ShorterWay(std::numeric_limits<float>::quiet_NaN(), 5.f) == 0.f);
    REQUIRE(ShorterWay(5.f, std::numeric_limits<float>::infinity()) == 0.f);
}

TEST_CASE("Two clocks agree across midnight but not across a whole day", "[gardner.clock]")
{
    REQUIRE(SameMoment(12.f, 12.04f, true));
    REQUIRE_FALSE(SameMoment(12.f, 12.06f, true));
    REQUIRE_FALSE(SameMoment(12.f, 12.f, false));
    REQUIRE(SameMoment(23.99f, 0.01f, false));
    REQUIRE(SameMoment(0.01f, 23.99f, false));
    REQUIRE_FALSE(SameMoment(23.99f, 0.01f, true));
    REQUIRE_FALSE(SameMoment(12.f, 0.f, true));
}

TEST_CASE("Somebody in a loading screen has to agree as well, a game that hangs is not waited for", "[gardner.clock]")
{
    REQUIRE(SilentFor(0, 50000) == 0);
    REQUIRE(SilentFor(50000, 50000) == 0);
    REQUIRE(SilentFor(50001, 50000) == 0);
    REQUIRE(SilentFor(47500, 50000) == 2500);

    const auto ask = [](float aHours, uint64_t aSilence)
    {
        WaitVote vote;
        vote.Add(24.f, 0);
        vote.Add(aHours, aSilence);
        return vote;
    };
    // A door, and a journey in a game with many mods.
    for (const uint64_t silence : {0, 2501, 10000, 60000})
    {
        REQUIRE(ask(0.f, silence).Required == 2);
        REQUIRE(ask(0.f, silence).Skip() == 0.f);
    }
    REQUIRE(ask(0.f, 60001).Skip() == 24.f);

    // A request counts for as long as its game is there.
    REQUIRE(ask(5.f, 2500).Skip() == 5.f);
    REQUIRE(ask(5.f, 2501).Skip() == 0.f);
    REQUIRE(ask(5.f, 60001).Skip() == 24.f);

    // The others read whom they are waiting for.
    WaitVote vote;
    REQUIRE(vote.Add(0.f, 0));
    REQUIRE(vote.Add(0.f, 60000));
    REQUIRE(vote.Add(5.f, 2501));
    REQUIRE_FALSE(vote.Add(5.f, 2500));
    REQUIRE_FALSE(vote.Add(0.f, 60001));
}

TEST_CASE("Time moves on once everybody who is playing wants to wait", "[gardner.clock]")
{
    const auto count = [](std::initializer_list<float> aHours)
    {
        WaitVote vote;
        for (const float hours : aHours)
            vote.Add(hours, 0);
        return vote;
    };

    // Alone, one request is enough.
    REQUIRE(count({7.f}).Skip() == 7.f);
    REQUIRE(count({0.f}).Skip() == 0.f);
    // All of them can hang in the same moment. Then nobody has agreed.
    REQUIRE(count({}).Skip() == 0.f);

    REQUIRE(count({8.f, 0.f}).Skip() == 0.f);
    REQUIRE(count({8.f, 24.f, 0.f}).Skip() == 0.f);
    REQUIRE(count({8.f, 24.f, 3.f}).Skip() == 3.f);
    REQUIRE(count({24.f, 24.f}).Skip() == 24.f);
    // Some mods allow longer waits. A party does not lose more than a day at once.
    REQUIRE(count({72.f, 48.f}).Skip() == 24.f);

    const float nan = std::numeric_limits<float>::quiet_NaN();
    REQUIRE(count({8.f, nan}).Skip() == 0.f);
    REQUIRE(count({nan, 8.f}).Skip() == 0.f);
    REQUIRE(count({-5.f}).Skip() == 0.f);

    // Everybody hears of a new request, of one that is taken back and of players who come and go meanwhile.
    REQUIRE(count({8.f, 0.f}).DiffersFrom({}));
    REQUIRE(count({0.f, 0.f}).DiffersFrom(count({8.f, 0.f})));
    REQUIRE(count({8.f, 0.f, 0.f}).DiffersFrom(count({8.f, 0.f})));
    REQUIRE_FALSE(count({6.f, 0.f}).DiffersFrom(count({8.f, 0.f})));
    REQUIRE_FALSE(count({0.f, 0.f}).DiffersFrom(count({0.f})));
    REQUIRE_FALSE(count({0.f, 0.f}).DiffersFrom({}));
}

TEST_CASE("The date goes along with a clock in both directions", "[gardner.clock]")
{
    auto clock = At(22.f, 31);
    clock.AddHours(3.f);
    REQUIRE(Shows(clock, 1.f, 1, 8));
    clock.AddHours(-3.f);
    REQUIRE(Shows(clock, 22.f, 31));
    clock.AddHours(-22.f);
    REQUIRE(Shows(clock, 0.f, 31));

    // A turn of the year and the short second month.
    clock = At(23.f, 31, 11);
    clock.AddHours(2.f);
    REQUIRE(Shows(clock, 1.f, 1, 0, 202));
    clock.AddHours(-2.f);
    REQUIRE(Shows(clock, 23.f, 31, 11));
    clock = At(1.f, 1, 2);
    clock.AddHours(-2.f);
    REQUIRE(Shows(clock, 23.f, 28, 1));
    clock = At(0.5f, 1, 0, 0);
    clock.AddHours(-1.f);
    REQUIRE(Shows(clock, 23.5f, 31, 11, 0));

    // A whole day of waiting, and a step back that is too small for the number the hour is kept in.
    clock = At(7.f, 17);
    clock.AddHours(24.f);
    REQUIRE(Shows(clock, 7.f, 18));
    clock = At(0.f, 5);
    clock.AddHours(-1e-9f);
    REQUIRE(Shows(clock, 0.f, 5));
}

TEST_CASE("Two clocks count the same time whatever their frame rate is", "[gardner.clock]")
{
    // Three hours in steps of so many milliseconds
    for (const uint64_t step : {5, 7, 8, 11, 16, 17, 33})
    {
        auto clock = At(17.f, 1, 0);
        uint64_t elapsed = 0;
        for (; elapsed < 3 * 3600000; elapsed += step)
            clock.Update(step);
        const float shown = clock.m_timeModel.Day * 24.f + clock.m_timeModel.Time;
        REQUIRE(shown == Approx(24. + 17. + elapsed / 180000.).margin(0.001));
    }
}

TEST_CASE("A guest sees the date and the age that belong to the hour they are taken to", "[gardner.clock]")
{
    for (float own = 0.25f; own < 24.f; own += 0.5f)
    {
        for (float shared = 0.f; shared < 24.f; shared += 0.5f)
        {
            // Frame by frame, as the game shows it.
            const float way = ShorterWay(own, shared);
            const double start = 40. + own / 24.;
            GameDays days{40, start};
            float before = way;
            for (int frame = 1; frame <= 300; ++frame)
            {
                const float left = way * (300 - frame) / 300.f;
                auto shown = At(shared, 10);
                shown.AddHours(-left);
                const auto next = GameDays::Advance(days.Passed, before - left, shown.m_timeModel.Time);
                REQUIRE(next.Passed >= days.Passed);
                days = next;
                before = left;
            }
            const double lead = GameLead::Of(days.Passed, days.Midnights, shared).Days;
            if (way > 0.f)
            {
                REQUIRE(days.Passed == Approx(start + way / 24.).margin(0.0001));
                REQUIRE(days.Midnights == (shared < own ? 41u : 40u));
                REQUIRE(lead == Approx(0.).margin(1e-6));
            }
            else
            {
                // Back to the evening before counts no midnight, neither now nor later.
                REQUIRE(days.Passed == Approx(start).margin(0.0001));
                REQUIRE(days.Midnights == (shared > own ? 39u : 40u));
                REQUIRE(lead == Approx(-way / 24.).margin(0.0001));
            }
        }
    }
}

TEST_CASE("Hours that a party waits count in full and once for everybody", "[gardner.clock]")
{
    // A guest whose own hour was up to half a day ahead has an age that the hour has not caught up with yet.
    for (const double lead : {0., 0.2, 5., 11.9})
    {
        for (const float waited : {1.f, 7.5f, 12.f, 13.f, 24.f})
        {
            for (float hour = 0.5f; hour < 24.f; hour += 1.f)
            {
                const double age = 40. + (hour + lead) / 24.;
                const double end = age + waited / 24.;
                auto clock = At(hour, 10);
                clock.AddHours(waited);
                const float later = clock.m_timeModel.Time;
                // The game has counted all hours itself, a part of them because the wait was broken off, or none.
                for (const double part : {1., 0.4, 0.})
                {
                    const double counted = 40. + (hour + waited * part) / 24.;
                    const auto days = GameDays::Follow(std::max(counted, end), later);
                    REQUIRE(days.Passed == Approx(end).margin(1e-6));
                    REQUIRE(days.Midnights == 40u + (clock.m_timeModel.Day - 10u));
                    REQUIRE(GameLead::Of(days.Passed, days.Midnights, later).Days == Approx(lead / 24.).margin(1e-6));
                }
            }
        }
    }
}

TEST_CASE("A guest who goes on alone does not get younger", "[gardner.clock]")
{
    // Their game runs its own clock again, which knows no more than the midnights and the hour.
    const float step = 0.016f * 20.f / 3600.f;
    for (const double ahead : {0., 0.3, 6., 11.9})
    {
        const double start = 40. + (20. + ahead) / 24.;
        auto lead = GameLead::Of(start, 40, 20.f);
        REQUIRE(lead.Days == Approx(ahead / 24.).margin(1e-9));

        double age = start, hour = 20., met = -1.;
        uint32_t midnights = 40;
        bool forward = true;
        for (double elapsed = 0.; elapsed < 30.; elapsed += step)
        {
            hour += step;
            if (hour >= 24.)
            {
                hour -= 24.;
                ++midnights;
            }
            const double next = lead.Follow(midnights, static_cast<float>(hour), false);
            forward &= next > age;
            age = next;
            if (met < 0. && lead.Days == 0.)
                met = elapsed;
        }
        REQUIRE(forward);
        REQUIRE(met == Approx(2. * ahead).margin(0.01));
        REQUIRE(age == Approx(42. + 2. / 24.).margin(0.0001));

        // Every hour of a wait counts, however far ahead the save is. Of a sentence only what goes beyond that.
        lead = GameLead::Of(start, 40, 20.f);
        for (int waited = 1; waited <= 9; ++waited)
            REQUIRE(lead.Follow(waited < 4 ? 40 : 41, std::fmod(20.f + waited, 24.f), true) == Approx(start + waited / 24.).margin(1e-6));
        REQUIRE(lead.Follow(41, 13.f, false) == Approx(std::max(start + 13. / 24., 41. + 13. / 24.)).margin(1e-6));
        REQUIRE(lead.Follow(42, 13.f, false) == Approx(42. + 13. / 24.).margin(1e-6));
    }

    // A script that turns the clock back takes the age along, as it does offline.
    auto lead = GameLead::Of(41., 40, 18.f);
    REQUIRE(lead.Follow(40, 7.f, false) == Approx(40. + 13. / 24.).margin(1e-6));
    // The hour has overtaken this save meanwhile, and nothing is left to keep.
    REQUIRE(GameLead::Of(40.2, 40, 18.f).Days == 0.);
}
