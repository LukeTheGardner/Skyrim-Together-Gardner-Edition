#include <catch2/catch.hpp>
#include <Gardner/PartyPlace.h>

using Gardner::PartyPlace;

TEST_CASE("Only the lost member fits the place their party keeps", "[gardner.party_place]")
{
    const PartyPlace place{"Peer-B", "127.0.0.1", 5000, 605000};
    REQUIRE(place.Fits("Peer-B", "127.0.0.1", 5000));
    REQUIRE(place.Fits("Peer-B", "127.0.0.1", 90000));
    REQUIRE_FALSE(place.Fits("Peer-C", "127.0.0.1", 90000));
    REQUIRE_FALSE(place.Fits("peer-b", "127.0.0.1", 90000));
    REQUIRE_FALSE(place.Fits("Peer-B", "127.0.0.2", 90000)); // the same name in another house
    REQUIRE_FALSE(place.Fits("Peer-B", "127.0.0.1", 4999));  // and in the same house, next to the lost member
}

TEST_CASE("Every return leads to one question", "[gardner.party_place]")
{
    PartyPlace place{"Peer-B", "127.0.0.1", 5000, 605000};
    REQUIRE(place.Ask(7, 1));
    REQUIRE_FALSE(place.Ask(7, 1));
    REQUIRE(place.Ask(7, 3)); // somebody else leads now, the old invitation is void
    REQUIRE_FALSE(place.Ask(7, 3));
    REQUIRE(place.Ask(9, 3)); // crashed again
    REQUIRE_FALSE(place.Ask(9, 3));
}
