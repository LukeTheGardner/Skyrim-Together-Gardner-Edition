#include <catch2/catch.hpp>
#include <Gardner/ScriptFunctions.h>

TEST_CASE("A script function is found however the game spells it", "[gardner.scripts]")
{
    int ghost{}, dead{};
    Gardner::ScriptFunctions functions;
    functions.Add("actor", "isGhost", &ghost);
    functions.Add("Actor", "IsDead", &dead);

    CHECK(functions.Find("Actor", "IsGhost") == &ghost);
    CHECK(functions.Find("Actor", "IsDead") == &dead);
    CHECK(functions.Find("ACTOR", "isdead") == &dead);
    CHECK(functions.Find("ActorBase", "IsGhost") == nullptr);
    CHECK(functions.Find("Actor", "IsGhos") == nullptr);

    // The last one counts, as in the game.
    functions.Add("Actor", "IsGhost", &dead);
    CHECK(functions.Find("actor", "isghost") == &dead);
}

TEST_CASE("A script function that is not there is reported once", "[gardner.scripts]")
{
    const Gardner::ScriptFunctions functions;
    CHECK(functions.FirstMiss("Actor", "IsGhost"));
    CHECK_FALSE(functions.FirstMiss("Actor", "IsGhost"));
    CHECK_FALSE(functions.FirstMiss("actor", "isghost"));
    CHECK(functions.FirstMiss("Actor", "IsDead"));
}
