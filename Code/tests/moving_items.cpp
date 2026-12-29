#include <catch2/catch.hpp>

#include <Gardner/MovingItems.h>
#include <thread>

using Gardner::MovingItems;

namespace
{
struct Item
{
    uint32_t ModId{}, BaseId{};
};
}

TEST_CASE("Two takes from the same stack at once are reported one after the other", "[gardner.moving]")
{
    const Item gold{0, 0xF}, arrows{0, 0x1397D}, fromMod{1, 0xF};
    MovingItems moves;
    const auto first = moves.Begin(0x100, gold, -1), second = moves.Begin(0x100, gold, -3);
    moves.Begin(0x100, arrows, -5);
    moves.Begin(0x200, gold, -7);
    moves.Begin(0x100, fromMod, -9);
    // Of ten coins six are left when the first report is due.
    REQUIRE(6 + 1 - moves.Report(first, 0x100, gold) == 10);
    REQUIRE(6 + 3 - moves.Report(second, 0x100, gold) == 9);
    REQUIRE(moves.Report(0, 0x100, gold) == 0);
    REQUIRE(moves.Report(0, 0x200, gold) == -7);
    REQUIRE((moves.Busy(0x100) && moves.Busy(0x200) && !moves.Busy(0x300)));

    SECTION("in whatever order the reports come")
    {
        const auto one = moves.Begin(0x100, gold, -1), two = moves.Begin(0x100, gold, 2);
        REQUIRE(11 - 2 - moves.Report(two, 0x100, gold) == 10);
        REQUIRE(11 + 1 - moves.Report(one, 0x100, gold) == 12);
    }
    SECTION("not after another save was loaded or the session has ended")
    {
        Gardner::g_boundary.SignalLoad();
        REQUIRE_FALSE(moves.Busy(0x200));
        REQUIRE(moves.Report(0, 0x200, gold) == 0);
        moves.Begin(0x200, gold, -7);
        REQUIRE(moves.Busy(0x200));
        Gardner::g_boundary.ChangeLink();
        const auto now = moves.Begin(0x200, gold, -2);
        REQUIRE(moves.Report(0, 0x200, gold) == -2);
        REQUIRE(moves.Report(now, 0x200, gold) == 0);
        REQUIRE_FALSE(moves.Busy(0x200));
    }
}

TEST_CASE("Moves that nobody ever reports do not pile up", "[gardner.moving]")
{
    const Item gold{0, 0xF};
    MovingItems moves;
    std::vector<std::thread> game;
    for (int i = 0; i != 4; ++i)
        game.emplace_back([&] { for (int n = 0; n != 3000; ++n) moves.Begin(0x100, gold, -1); });
    for (auto& thread : game)
        thread.join();
    REQUIRE(moves.Report(0, 0x100, gold) == -4096);
}
