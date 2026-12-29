#include <catch2/catch.hpp>
#include <Gardner/Homes.h>

TEST_CASE("A homestead and what stands in it belongs to one player", "[gardner.homes]")
{
    for (const uint32_t room : {0x3002FECu, 0x3004849u, 0x3011CB3u, 0x3015154u, 0x3016A55u, 0x3016A56u})
        CHECK(Gardner::HomesteadRoom(room));
    CHECK_FALSE(Gardner::HomesteadRoom(0x2FEC));    // the same number in another file
    CHECK_FALSE(Gardner::HomesteadRoom(0x2002FEC));
    CHECK_FALSE(Gardner::HomesteadRoom(0));

    for (const uint32_t chest : {0x3003055u, 0x3008370u, 0x3008372u, 0x3008374u, 0x3012A54u})
        CHECK(Gardner::HomesteadChest(chest));
    CHECK_FALSE(Gardner::HomesteadChest(0x8370));

    for (const uint32_t record : {0x89A85u, 0x3008B32u, 0x3015D5Du})
        CHECK(Gardner::Mannequin(record));
    CHECK_FALSE(Gardner::Mannequin(0x7));
    CHECK_FALSE(Gardner::Mannequin(0x3089A85));
}
