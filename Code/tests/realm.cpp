#include <catch2/catch.hpp>
#include <Gardner/Realm.h>
#include <set>

using Gardner::Realm;

TEST_CASE("Every party and every lone player has a world of their own", "[gardner.realm]")
{
    // The first party of a server has the number zero, the first player the number one.
    std::set<Realm> worlds{Realm{}};
    for (uint32_t id : {0u, 1u, 2u, 0xFFFFFFFFu})
        REQUIRE(worlds.insert(Realm::OfParty(id)).second);
    for (uint32_t id : {1u, 2u, 0xFFFFFFFFu})
        REQUIRE(worlds.insert(Realm::OfPlayer(id)).second);

    REQUIRE(Realm::OfParty(3) == Realm::OfParty(3));
    REQUIRE(Realm::OfPlayer(3) == Realm::OfPlayer(3));
    REQUIRE(Realm::OfParty(3) != Realm::OfPlayer(3));
}
