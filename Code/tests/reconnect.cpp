#include <Gardner/Reconnect.h>
#include <catch2/catch.hpp>

using Gardner::Reconnect;

TEST_CASE("A lost connection is tried again for about two minutes", "[gardner.reconnect]")
{
    Reconnect link;
    REQUIRE_FALSE(link.Due(1'000'000));
    REQUIRE(link.Lost(1000));
    REQUIRE_FALSE(link.Due(2999));
    REQUIRE(link.Due(3000));
    uint64_t now = 1000;
    size_t attempts = 0;
    for (bool more = true; more;)
    {
        while (!link.Due(now))
            now += 100;
        ++attempts;
        more = link.Failed(now);
    }
    REQUIRE(attempts == Reconnect::kWaits.size());
    REQUIRE((now > 100'000 && now < 140'000));
    REQUIRE_FALSE((link.Active() || link.Due(now + 1'000'000)));
}

TEST_CASE("Only somebody whose connection was restored goes back without being asked", "[gardner.reconnect]")
{
    Reconnect link;
    link.Online(1000);
    REQUIRE_FALSE(link.Fresh(1001));
    REQUIRE(link.Lost(5000));
    REQUIRE_FALSE(link.Fresh(5001));
    link.Online(9000);
    REQUIRE((link.Fresh(9001) && !link.Active() && !link.Fresh(9000 + Reconnect::kFresh)));
    link.Stop();
    REQUIRE_FALSE((link.Fresh(9001) || link.Failed(9001)));
}

TEST_CASE("A connection that breaks off right after every return is given up", "[gardner.reconnect]")
{
    Reconnect link;
    uint64_t now = 1000;
    int returns = 0;
    while (link.Lost(now))
    {
        while (!link.Due(now))
            now += 100;
        link.Online(now);
        now += 1000;
        REQUIRE(++returns < 20);
    }
    REQUIRE((returns == static_cast<int>(Reconnect::kWaits.size()) && !link.Active()));
    // One that has held for a while begins anew.
    REQUIRE(link.Lost(now));
    link.Online(now + 3000);
    REQUIRE(link.Lost(now + 3000 + Reconnect::kFresh));
    REQUIRE(link.Due(now + 5000 + Reconnect::kFresh));
}
