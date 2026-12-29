#include <Gardner/LabPolicy.h>
#include <catch2/catch.hpp>

TEST_CASE("Server rejects the household port before attempting any bind", "[gardner.endpoint]")
{
    REQUIRE_FALSE(Gardner::IsLabEndpointAllowed(10578, false));
    REQUIRE_FALSE(Gardner::IsLabEndpointAllowed(0, false));
    REQUIRE_FALSE(Gardner::IsLabEndpointAllowed(65536, false));
    REQUIRE_FALSE(Gardner::IsLabEndpointAllowed(65536 + 31584, false));
    REQUIRE_FALSE(Gardner::IsLabEndpointAllowed(31584, true));
    REQUIRE(Gardner::IsLabEndpointAllowed(31584, false));
}

TEST_CASE("Local client accepts only its dedicated endpoint before port conversion", "[gardner.endpoint]")
{
    REQUIRE(Gardner::IsLabDestination("127.0.0.1", 31584));
    REQUIRE(Gardner::IsLabDestination("localhost", 31584));
    for (const int port : {0, -1, 10578, 65536 + 31584, 31584 - 65536, 31585})
        REQUIRE_FALSE(Gardner::IsLabDestination("127.0.0.1", port));
    for (const char* pHost : {"", "127.0.0.2", "127.1", "192.0.2.1", "::", "localhost.", "localhost:10578", "0.0.0.0"})
        REQUIRE_FALSE(Gardner::IsLabDestination(pHost, 31584));
    REQUIRE_FALSE(Gardner::IsLabDestination(std::string_view{"localhost\0x", 11}, 31584));
}
