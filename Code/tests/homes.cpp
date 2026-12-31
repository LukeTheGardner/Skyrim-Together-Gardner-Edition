#include <catch2/catch.hpp>
#include <Gardner/GeneratedHomeDoors.h>
#include <Gardner/Homes.h>
#include <set>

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

TEST_CASE("Every home has a way out", "[gardner.homes]")
{
    std::set<uint32_t> homes, doors;
    for (const auto& door : Gardner::HomeDoors)
    {
        CHECK(Gardner::PersonalHome(door.Room));
        CHECK(doors.insert(door.Inside).second);
        CHECK(doors.insert(door.Outside).second);
        CHECK(door.Land != 0);
        homes.insert(door.Room);
    }
    for (const auto& home : Gardner::kTownHomes)
        CHECK(homes.contains(home.Cell));
    for (const uint32_t room : {0x3002FECu, 0x3011CB3u, 0x3016A56u, Gardner::kSeverinManor})
        CHECK(homes.contains(room));
    CHECK(homes.size() == 9);
}

TEST_CASE("A cellar belongs to the house above it", "[gardner.homes]")
{
    CHECK(Gardner::SameHome(0x3004849, 0x3002FEC));
    CHECK(Gardner::SameHome(0x3011CB3, 0x3015154));
    CHECK(Gardner::SameHome(0x3016A55, 0x3016A56));
    CHECK(Gardner::SameHome(0x165A8, 0x165A8));
    CHECK_FALSE(Gardner::SameHome(0x3004849, 0x3011CB3));
    CHECK_FALSE(Gardner::SameHome(0x165A8, 0x16778));
    CHECK_FALSE(Gardner::SameHome(0x1605E, 0x1605E)); // an inn
    CHECK_FALSE(Gardner::SameHome(0, 0));
    CHECK(Gardner::HomeKey(0x165A8) == 0x93B08);
    CHECK(Gardner::HomeKey(Gardner::kSeverinManor) == Gardner::kSeverinKey);
    CHECK_FALSE(Gardner::HomeKey(0x3002FEC));
    CHECK_FALSE(Gardner::HomeKey(0x1605E));
}
