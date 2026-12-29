#include <Gardner/Garrison.h>
#include <algorithm>
#include <initializer_list>
#include <catch2/catch.hpp>

using Gardner::WarSide;

namespace
{
WarSide Side(std::initializer_list<uint32_t> aFactions)
{
    return Gardner::SideOf([&](const uint32_t aFaction) { return std::find(aFactions.begin(), aFactions.end(), aFaction) != aFactions.end(); });
}
}

TEST_CASE("A town guard stands for the side that holds the town", "[gardner.garrison]")
{
    // As the game's records have them, with the faction for the player's own oath, the one for guards and the hold's
    REQUIRE(Side({0x2BF9A, 0x1C9FC, 0x28848, 0x86EEE, 0x267EA}) == WarSide::Imperial);
    REQUIRE(Side({0x2BF9B, 0x1C9FD, 0x28848, 0x86EEE, 0x267EA}) == WarSide::Sons);
    // Guards of a hold that takes no side, and a player who has only sworn the oath
    REQUIRE(Side({0x86EEE, 0x267EA}) == WarSide::None);
    REQUIRE(Side({0x2BF9A}) == WarSide::None);
    REQUIRE(Side({0x2BF9B}) == WarSide::None);
    REQUIRE(Side({}) == WarSide::None);
    REQUIRE(Side({0x1C9FC, 0x1C9FD}) == WarSide::None);
}

TEST_CASE("The helpers of a partner's mission fight the garrison they were sent against", "[gardner.garrison]")
{
    for (const uint32_t helper : {0xD67A0u, 0xD67A2u, 0xD67ACu})
        REQUIRE(Gardner::SentByMission(helper));
    for (const uint32_t other : {0u, 0xD67A1u, 0x23FBEu, 0x10D67A0u})
        REQUIRE_FALSE(Gardner::SentByMission(other));
}
