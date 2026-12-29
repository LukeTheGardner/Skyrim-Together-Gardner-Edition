#include <Gardner/Combat.h>
#include <catch2/catch.hpp>
#include <limits>

TEST_CASE("Late join estimates respect the sign of damage, healing and bounded values", "[gardner.combat]")
{
    using namespace Gardner;
    REQUIRE(HealthAfter(100.f, -25.f, 100.f) == 75.f);
    REQUIRE(HealthAfter(75.f, 10.f, 100.f) == 85.f);
    REQUIRE(HealthAfter(75.f, 100.f, 100.f) == 100.f);
    REQUIRE(HealthAfter(125.f, 1.f, 100.f) == 125.f);
    REQUIRE(HealthAfter(1.f, -10.f, 100.f) == 0.f);
    REQUIRE(HealthAfter(120.f, -10.f, 0.f) == 110.f);
    REQUIRE_FALSE(ValidDelta(std::numeric_limits<float>::quiet_NaN(), false));
    REQUIRE_FALSE(ValidDelta(std::numeric_limits<float>::infinity(), false));
    REQUIRE_FALSE(ValidDelta(-1000001.f, false));
    REQUIRE_FALSE(ValidDelta(0.f, false));
    REQUIRE_FALSE(ValidDelta(10.f, true));
    REQUIRE(ValidDelta(-0.1f, true));
}

TEST_CASE("Every save measures what is left of an NPC with its own maximum", "[gardner.combat]")
{
    using namespace Gardner;
    for (uint32_t i = 0; i < 165; ++i)
        REQUIRE(Vital(i) == (i == 24 || i == 25 || i == 26));
    // Half of 300 is half of 100, whether it is lost or healed.
    REQUIRE(OwnShare(150.f, 100.f, 300.f) == Approx(50.f));
    REQUIRE(OwnShare(-30.f, 100.f, 300.f) == Approx(-10.f));
    REQUIRE(OwnShare(20.f, 300.f, 100.f) == Approx(60.f));
    REQUIRE(OwnShare(0.f, 100.f, 300.f) == 0.f);
    // Whoever still lives with the owner does so here.
    REQUIRE(OwnShare(0.1f, 25.f, 3000.f) > 0.f);
    // Equal maxima do not change a single bit.
    for (const float health : {299.9f, 100.1f, 0.3f})
        REQUIRE(OwnShare(health, 317.7f, 317.7f) == health);
    for (const float unknown : {0.f, -5.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
    {
        REQUIRE(OwnShare(80.f, 100.f, unknown) == 80.f);
        REQUIRE(OwnShare(80.f, unknown, 100.f) == 80.f);
    }
}
