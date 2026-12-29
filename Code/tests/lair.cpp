#include <catch2/catch.hpp>
#include <Gardner/Lair.h>

using Gardner::Lair;

namespace
{
constexpr uint32_t kLying = 5u << 14, kAlmost = 6u << 14, kAsleep = 7u << 14, kWaking = 8u << 14, kSits = 3u << 14, kWalks = 1u << 6;
constexpr const char *kIn = "IdleSleepLayEnterInstant", *kOut = "IdleSleepLayExitStart";
constexpr uint32_t kUse = Lair::kUseFurniture, kSwing = 0x13005, kIdle = 0x13002;

Lair Sleeper()
{
    Lair lair;
    lair.Look(true, 1);
    return lair;
}
}

TEST_CASE("Only getting up is for a copy that sleeps", "[gardner.lair]")
{
    auto lair = Sleeper();
    REQUIRE(lair.Ignores(kIdle, kAsleep, "", 1000));
    REQUIRE(lair.Ignores(kSwing, kWalks, "attackStart", 1000));
    for (const char* pOut : {kOut, "idleSleepHoleExitMediumStart", "forceFurnExit", "returnToDefault"})
        for (const uint32_t state : {kAsleep, kWaking, kAsleep | kWalks})
            REQUIRE_FALSE(lair.Ignores(kUse, state, pOut, 1000));

    Lair awake;
    awake.Look(false, 1);
    Lair unknown;
    for (const uint32_t action : {kIdle, kSwing, kUse})
        for (const uint32_t state : {0u, kAsleep})
        {
            REQUIRE_FALSE(awake.Ignores(action, state, kOut, 1000));
            REQUIRE_FALSE(unknown.Ignores(action, state, kOut, 1000));
        }
}

TEST_CASE("A body that has just appeared is looked at for a while", "[gardner.lair]")
{
    Lair lair;
    lair.Look(false, 5000);
    REQUIRE_FALSE(lair.Known);
    // Nothing is held back from it meanwhile.
    REQUIRE_FALSE(lair.Ignores(kUse, kLying, kIn, 5000));
    lair.Look(true, 5100);
    REQUIRE(lair.Known);
    REQUIRE(lair.Sleeps);

    Lair awake;
    awake.Look(false, 5000);
    awake.Look(false, 6990);
    REQUIRE_FALSE(awake.Known);
    awake.Look(false, 7000);
    REQUIRE(awake.Known);
    REQUIRE_FALSE(awake.Sleeps);
}

TEST_CASE("The way into the furniture is not the way out", "[gardner.lair]")
{
    // The owner's one lies down while its game loads, and the server tells that to whoever comes later. By then the engine may
    // have written down already that the body wants to sleep.
    for (const char* pIn : {kIn, "idleSleepStandEnterInstant", "IdleSitSlouched2IdleEnterInstant", "idleH_portEnterInstant", "idleSleepPodEnterInstant"})
        for (const uint32_t state : {0u, kLying, kAlmost, kAsleep, kWaking, kSits})
        {
            auto lair = Sleeper();
            REQUIRE(lair.Ignores(kUse, state, pIn, 1000));
            REQUIRE_FALSE(lair.LeftBehind(9000));
            REQUIRE(lair.Sleeps);
        }
    // Nobody leaves it before they sleep. Without a name it can be anything.
    REQUIRE_FALSE(Lair::GetsUp(kUse, 0, kOut));
    REQUIRE_FALSE(Lair::GetsUp(kUse, kLying, kOut));
    REQUIRE_FALSE(Lair::GetsUp(kUse, kAsleep, ""));
    REQUIRE_FALSE(Lair::GetsUp(kIdle, kAsleep, kOut));
}

TEST_CASE("A copy that could not play the way out gets up all the same", "[gardner.lair]")
{
    auto lair = Sleeper();
    REQUIRE_FALSE(lair.Ignores(kUse, kAsleep, kOut, 1000));
    REQUIRE_FALSE(lair.LeftBehind(1600));
    REQUIRE(lair.LeftBehind(1700));
}

TEST_CASE("A copy whose owner's one is up doesn't lie there for long", "[gardner.lair]")
{
    // It walks away.
    auto lair = Sleeper();
    lair.See(0.f, 1000);
    REQUIRE_FALSE(lair.LeftBehind(9000));
    lair.See(200.f, 9000);
    REQUIRE_FALSE(lair.LeftBehind(9600));
    REQUIRE(lair.LeftBehind(9700));
    REQUIRE_FALSE(lair.Sleeps);
    REQUIRE_FALSE(lair.LeftBehind(20000));

    // It fights where it is.
    lair = Sleeper();
    REQUIRE(lair.Ignores(kSwing, kWalks, "", 1000));
    REQUIRE(lair.Ignores(kSwing, kWalks, "", 1500));
    REQUIRE(lair.LeftBehind(1700));
}

TEST_CASE("One that has just lain down is not up", "[gardner.lair]")
{
    // The owner's game loads. Its own one stands for a moment before it is in its alcove.
    auto lair = Sleeper();
    REQUIRE(lair.Ignores(kIdle, 0, "", 1000));
    REQUIRE(lair.Ignores(kUse, 0, kIn, 1100));
    REQUIRE_FALSE(lair.LeftBehind(5000));
    REQUIRE(lair.Ignores(kIdle, 0, "", 6000));
    REQUIRE(lair.Ignores(kIdle, kAsleep, "", 6100));
    REQUIRE_FALSE(lair.LeftBehind(9000));

    // Nothing to do for those who don't sleep
    Lair awake;
    awake.Look(false, 1);
    awake.See(5000.f, 1000);
    REQUIRE_FALSE(awake.LeftBehind(9000));
}

TEST_CASE("A blow hits whoever stands in front of the one who strikes", "[gardner.lair]")
{
    REQUIRE(Lair::Struck(120.f, 0.f, 0.f));
    REQUIRE(Lair::Struck(100.f, 90.f, -60.f));
    REQUIRE(Lair::Struck(100.f, -90.f, 60.f));
    // Too far away, behind, beside, and on another floor
    REQUIRE_FALSE(Lair::Struck(170.f, 0.f, 0.f));
    REQUIRE_FALSE(Lair::Struck(130.f, 100.f, 0.f));
    REQUIRE_FALSE(Lair::Struck(-50.f, 0.f, 0.f));
    REQUIRE_FALSE(Lair::Struck(50.f, 90.f, 0.f));
    REQUIRE_FALSE(Lair::Struck(50.f, -90.f, 0.f));
    REQUIRE_FALSE(Lair::Struck(100.f, 0.f, 120.f));
    REQUIRE_FALSE(Lair::Struck(100.f, 0.f, -120.f));
}
