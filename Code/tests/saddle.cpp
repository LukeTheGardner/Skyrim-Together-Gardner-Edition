#include <catch2/catch.hpp>
#include <Gardner/Ride.h>

TEST_CASE("Only a look at the rider ends a ride", "[gardner][ride]")
{
    Gardner::Saddle saddle{1000};
    const auto see = [&](std::optional<bool> aSits, uint64_t aNow)
    {
        saddle.See(aSits, aNow);
        return saddle.Taken();
    };
    // Getting on takes a moment.
    REQUIRE(see(false, 1000));
    REQUIRE(see(false, 3999));
    REQUIRE(see(true, 5000));
    // An open map or a loading screen brings no news.
    REQUIRE(see(std::nullopt, 60000));
    REQUIRE_FALSE(saddle.Over(60000));
    // One odd look changes nothing for those who only watch.
    REQUIRE_FALSE(see(false, 70000));
    REQUIRE_FALSE(saddle.Over(71999));
    REQUIRE(see(true, 71999));
    REQUIRE_FALSE(saddle.Over(200000));
    REQUIRE_FALSE(see(false, 80000));
    REQUIRE_FALSE(see(false, 81000));
    REQUIRE_FALSE(see(std::nullopt, 81999));
    REQUIRE_FALSE(saddle.Over(81999));
    REQUIRE(saddle.Over(82000));
    // Whoever never got on does not keep the horse either.
    saddle = {100000};
    REQUIRE_FALSE(see(false, 103000));
    REQUIRE(saddle.Over(105000));
}
