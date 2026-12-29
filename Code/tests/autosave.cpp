#include <Gardner/Autosave.h>
#include <catch2/catch.hpp>
#include <limits>
#include <vector>

namespace
{
// Plays on for so many seconds at 20 frames a second, and tells at which second the game was saved.
std::vector<double> Play(Gardner::Autosave& arSave, double aSeconds, bool aQuiet = true, bool aSettled = true)
{
    std::vector<double> saves;
    const auto frames = static_cast<int>(aSeconds * 20.);
    for (int i = 1; i <= frames; ++i)
        if (arSave.Due(0.05, aQuiet, aSettled))
            saves.push_back(i * 0.05);
    return saves;
}
bool Near(double aTime, double aWanted) { return aTime > aWanted - 0.2 && aTime < aWanted + 0.2; }
}

TEST_CASE("The game saves every ten minutes of play", "[gardner.autosave]")
{
    Gardner::Autosave save;
    const auto saves = Play(save, 1900.);
    REQUIRE(saves.size() == 3);
    REQUIRE((Near(saves[0], 603.) && Near(saves[1], 1206.) && Near(saves[2], 1809.)));
}

TEST_CASE("Nothing is saved in a fight, a talk or a menu, and at once after it", "[gardner.autosave]")
{
    Gardner::Autosave save;
    REQUIRE(Play(save, 1500., false).empty());
    // One quiet moment between two blows is none.
    REQUIRE(Play(save, 2.5).empty());
    REQUIRE(Play(save, 1., false).empty());
    const auto saves = Play(save, 60.);
    REQUIRE((saves.size() == 1 && Near(saves[0], 3.)));
}

TEST_CASE("What nobody wants to do twice is saved sooner, but never in quick succession", "[gardner.autosave]")
{
    Gardner::Autosave save;
    REQUIRE(Play(save, 700.).size() == 1);
    // A step of a quest right after the last save waits, or all three autosaves would show the same minute.
    save.Worth = true;
    REQUIRE(Play(save, 150.).empty());
    const auto saves = Play(save, 100.);
    REQUIRE((saves.size() == 1 && Near(saves[0], 303. - 247.)));
    REQUIRE_FALSE(save.Worth);
    REQUIRE(Play(save, 550.).empty());
    REQUIRE(Play(save, 20.).size() == 1);
}

TEST_CASE("A save that was loaded by accident replaces nothing for ten minutes", "[gardner.autosave]")
{
    Gardner::Autosave save;
    REQUIRE(Play(save, 1000.).size() == 1);
    save.Loaded();
    save.Worth = true;
    REQUIRE(Play(save, 600.).empty());
    REQUIRE(Play(save, 10.).size() == 1);
}

TEST_CASE("An exchange is waited for, but not for good", "[gardner.autosave]")
{
    Gardner::Autosave save;
    REQUIRE(Play(save, 650., true, false).empty());
    REQUIRE(Play(save, 1.).size() == 1);
    // Something that never ends must not cost all autosaves.
    const auto saves = Play(save, 1000., true, false);
    REQUIRE((saves.size() == 1 && saves[0] > 700. && saves[0] < 730.));
}

TEST_CASE("A loading screen or a broken clock is no play", "[gardner.autosave]")
{
    Gardner::Autosave save;
    for (int i = 0; i < 100; ++i)
        REQUIRE_FALSE(save.Due(60., true, true));
    REQUIRE(save.Since < 30.);
    for (const double odd : {-1000., std::numeric_limits<double>::quiet_NaN(), 0.})
        REQUIRE_FALSE(save.Due(odd, true, true));
    REQUIRE(save.Since < 30.);
}
