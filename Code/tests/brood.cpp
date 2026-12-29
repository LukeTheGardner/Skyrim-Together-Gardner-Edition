#include <Gardner/Brood.h>
#include <catch2/catch.hpp>

TEST_CASE("A Wispmother's shades and a Seeker's images are made once for the party", "[gardner.brood]")
{
    const auto shades = Gardner::BroodOf(0xF1181);
    REQUIRE(shades);
    for (const uint32_t mother : {0x23ABDu, 0xD37F4u, 0x26C52u})
        REQUIRE(shades.MadeBy(mother));
    for (const uint32_t image : {0x4028E82u, 0x402856Bu, 0x4028E86u})
    {
        const auto images = Gardner::BroodOf(image);
        REQUIRE((images && images.Most == 3 && images.MadeBy(0x4028E83) && images.MadeBy(0x4030C8D)));
        REQUIRE_FALSE((images.MadeBy(image) || images.MadeBy(0x23ABD) || shades.MadeBy(image)));
    }
    // A mother herself, a wolf from a werewolf's howl and nobody
    for (const uint32_t other : {0x23ABDu, 0x4028E7Fu, 0xCF79Eu, 0u})
        REQUIRE_FALSE(Gardner::BroodOf(other));

    REQUIRE_FALSE(Gardner::TooMany(shades, false, 0));
    REQUIRE_FALSE(Gardner::TooMany(shades, false, 1));
    REQUIRE(Gardner::TooMany(shades, false, 2));
    REQUIRE(Gardner::TooMany(shades, true, 0));
}
