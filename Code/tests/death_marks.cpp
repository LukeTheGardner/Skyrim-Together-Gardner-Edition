#include <catch2/catch.hpp>
#include <Gardner/Respawn.h>

using Gardner::DeathMarks;

TEST_CASE("A save from a session does not keep its player from dying for good", "[gardner.respawn]")
{
    // Without other plugins every mark is one of ours. A quest that protects its player is asked separately.
    REQUIRE_FALSE(DeathMarks{}.FromSession(true));
    REQUIRE(DeathMarks{true, true, true}.FromSession(true));   // saved during a session
    REQUIRE(DeathMarks{true, true, false}.FromSession(true));  // saved after an older version gave back what it had found
    REQUIRE(DeathMarks{true, false, true}.FromSession(true));  // the record is only saved once something changed it
    REQUIRE(DeathMarks{false, false, true}.FromSession(true));

    // A mod that makes the player essential for its own purpose keeps that.
    REQUIRE(DeathMarks{true, true, true}.FromSession(false));
    REQUIRE_FALSE(DeathMarks{}.FromSession(false));
    REQUIRE_FALSE(DeathMarks{true, false, false}.FromSession(false));
    REQUIRE_FALSE(DeathMarks{true, true, false}.FromSession(false));
    REQUIRE_FALSE(DeathMarks{true, false, true}.FromSession(false));
}
