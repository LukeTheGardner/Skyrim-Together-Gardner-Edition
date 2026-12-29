#include <Gardner/Rest.h>
#include <catch2/catch.hpp>
#include <limits>

using Gardner::BodyWatch;

TEST_CASE("A body tells its place once, when it lies still", "[gardner.rest]")
{
    BodyWatch body;
    REQUIRE_FALSE(body.See(1000, 0.f, 0.f, 0.f));
    body.Fall(1000);
    uint64_t now = 1000;
    float x = 0.f;
    // Thrown for two seconds, then it slides a little.
    for (; now < 3000; now += 100)
        REQUIRE_FALSE(body.See(now, x += 40.f, 0.f, 0.f));
    int told = 0;
    uint64_t at = 0;
    for (; now < 9000; now += 100)
        if (body.See(now, x, 0.f, 0.f))
            ++told, at = now;
    REQUIRE((told == 1 && at >= 3900 && at <= 4100));
    REQUIRE_FALSE(body.Falls());
}

TEST_CASE("The moment before a body begins to fall is no rest", "[gardner.rest]")
{
    BodyWatch body;
    body.Fall(1000);
    for (uint64_t now = 1000; now < 1500 + BodyWatch::kStill; now += 100)
        REQUIRE_FALSE(body.See(now, 0.f, 0.f, 100.f));
    REQUIRE(body.See(1500 + BodyWatch::kStill, 0.f, 0.f, 100.f));
}

TEST_CASE("Nobody waits for ever for a body that floats away", "[gardner.rest]")
{
    BodyWatch body;
    body.Fall(1000);
    float y = 0.f;
    for (uint64_t now = 1000; now < 60'000; now += 100)
        REQUIRE_FALSE(body.See(now, 0.f, now < 20'000 ? y += 5.f : y, 0.f));
    REQUIRE_FALSE(body.Falls());
}

TEST_CASE("A body out of reach stays where the death was", "[gardner.rest]")
{
    REQUIRE(Gardner::LiesNear(100.f, 2000.f, -300.f, 0.f, 0.f, 0.f));
    REQUIRE_FALSE(Gardner::LiesNear(0.f, 0.f, -5000.f, 0.f, 0.f, 0.f));
    REQUIRE_FALSE(Gardner::LiesNear(4000.f, 0.f, 0.f, 0.f, 0.f, 0.f));
    REQUIRE_FALSE(Gardner::LiesNear(std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f, 0.f, 0.f, 0.f));
    REQUIRE_FALSE(Gardner::LiesNear(0.f, 0.f, std::numeric_limits<float>::infinity(), 0.f, 0.f, 0.f));
}
