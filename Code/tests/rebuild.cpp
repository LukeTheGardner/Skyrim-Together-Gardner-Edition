#include <catch2/catch.hpp>

#include <Gardner/Rebuild.h>

using namespace Gardner;

TEST_CASE("Only somebody who moves in another way has to be rebuilt for a quest")
{
    constexpr uint32_t cPlayable[] = {0x13740, 0x13741, 0x13742, 0x13743, 0x13744, 0x13745, 0x13746, 0x13747, 0x13748, 0x13749};
    constexpr uint32_t cVampires[] = {0x8883D, 0x8883A, 0x88794, 0x8883C, 0x88840, 0x88844, 0x88845, 0xA82B9, 0x88884, 0x88846};
    for (const uint32_t race : cPlayable)
    {
        for (const uint32_t other : cPlayable)
            REQUIRE(MovesAlike(race, other)); // an Orc and a Nord as the chief of the same camp
        for (const uint32_t other : cVampires)
        {
            REQUIRE(MovesAlike(race, other));
            REQUIRE(MovesAlike(other, race));
        }
    }
    REQUIRE(MovesAlike(0xD53, 0xD53));        // two draugr
    REQUIRE(MovesAlike(0x5000800, 0x5000800)); // the same race from a mod
    REQUIRE_FALSE(MovesAlike(0xD53, 0x131EF)); // a draugr and a dragon priest
    REQUIRE_FALSE(MovesAlike(0x13746, 0xD53)); // a Nord and a draugr
    REQUIRE_FALSE(MovesAlike(0x13746, 0x13768)); // the numbers next to them mean nothing
    REQUIRE_FALSE(MovesAlike(0x1373F, 0x13740));
    REQUIRE_FALSE(MovesAlike(0x13746, 0x5013746)); // a race from a mod may move in any way
    REQUIRE_FALSE(MovesAlike(0, 0));
}
