#include <Gardner/Farewell.h>
#include <catch2/catch.hpp>

using Gardner::Farewell;
using Step = Gardner::Farewell::Step;

TEST_CASE("Whoever leaves goes only after nobody has gone for them for a while", "[gardner.farewell]")
{
    Farewell calm;
    uint64_t now = 7000;
    for (; now < 7000 + Farewell::kCalm; now += 16)
        REQUIRE(calm.Look(now, false, false) == Step::Wait);
    REQUIRE(calm.Look(now, false, false) == Step::Go);

    // One enemy who comes back starts the wait again.
    Farewell again;
    now = 7000;
    for (; now < 7000 + Farewell::kCalm - 16; now += 16)
        REQUIRE(again.Look(now, false, false) == Step::Wait);
    REQUIRE(again.Look(now, true, false) == Step::Wait);
    const uint64_t from = now += 16;
    for (; now < from + Farewell::kCalm; now += 16)
        REQUIRE(again.Look(now, false, false) == Step::Wait);
    REQUIRE(again.Look(now, false, false) == Step::Go);
}

TEST_CASE("Time in which nobody thinks does not count for a farewell", "[gardner.farewell]")
{
    // A game that hangs or loads for a minute has not looked at any fight meanwhile.
    Farewell slow;
    REQUIRE(slow.Look(7000, false, false) == Step::Wait);
    uint32_t looks = 1;
    for (uint64_t now = 67000; slow.Look(now, false, false) == Step::Wait; now += 100)
        ++looks;
    REQUIRE(looks == Farewell::kLooks);

    Farewell paused;
    REQUIRE(paused.Look(7000, true, false) == Step::Wait);
    for (uint64_t now = 7016; now < 90000; now += 16)
        REQUIRE(paused.Look(now, now % 32 == 0, true) == Step::Wait);
    REQUIRE(paused.Look(90000, true, false) == Step::Wait);
    REQUIRE(paused.Look(90016, false, false) == Step::Wait);
    REQUIRE(paused.Look(90032, false, false) == Step::Wait);
}

TEST_CASE("An enemy who does not let go is told so more clearly, and never holds a body for good", "[gardner.farewell]")
{
    Farewell held;
    uint64_t now = 7000;
    uint32_t insisted = 0;
    Step step = Step::Wait;
    for (; step != Step::Go; now += 16)
    {
        step = held.Look(now, true, false);
        insisted += step == Step::Insist;
    }
    REQUIRE(now - 16 - 7000 >= Farewell::kNever);
    REQUIRE(now - 7000 < Farewell::kNever + 100);
    REQUIRE(insisted >= 4);

    // Whoever stops and begins again does think. Nothing may be deleted under them.
    Farewell restless;
    now = 7000;
    insisted = 0;
    for (uint32_t i = 0; i < 10000; ++i, now += 16)
    {
        const auto one = restless.Look(now, i % 20 != 0, false);
        REQUIRE(one != Step::Go);
        insisted += one == Step::Insist;
    }
    REQUIRE(insisted > 20);
}
