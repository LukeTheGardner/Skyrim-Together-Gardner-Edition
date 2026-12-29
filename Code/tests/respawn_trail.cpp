#include <catch2/catch.hpp>
#include <Gardner/Respawn.h>

#include <limits>

using Gardner::RespawnTrail;

namespace
{
constexpr float kNowhere = -1e9f;

// One player who is looked at once a second, and the one enemy near them
struct Walk
{
    RespawnTrail Trail;
    RespawnTrail::Point Here{};
    uint32_t Place{7};
    float Enemy{std::numeric_limits<float>::infinity()}, LoadedFrom{kNowhere};
    int Asked{};

    Walk() { Trail.Look(Place, Here, true); }
    void Go(int aSeconds, float aX, float aZ = 0.f, bool aOnFoot = true)
    {
        for (; aSeconds > 0; --aSeconds)
        {
            Here.X += aX;
            Here.Z += aZ;
            Trail.Look(Place, Here, aOnFoot);
        }
    }
    float Up(uint32_t aPlace = 7)
    {
        const auto loaded = [&](const RespawnTrail::Point& acPoint) { return ++Asked, acPoint.X >= LoadedFrom; };
        const auto point = Trail.Return(aPlace, loaded, [&](const RespawnTrail::Point& acPoint) { return std::abs(acPoint.X - Enemy); });
        if (!point)
            return kNowhere;
        Here.X = point->X;
        Here.Z = point->Z;
        return Here.X;
    }
};
}

TEST_CASE("A player gets up on their own way, about ten seconds back", "[gardner.respawn]")
{
    Walk run;
    run.Go(30, 370.f);
    REQUIRE(run.Up() == 20 * 370.f);

    // Slow steps add up to a way as well.
    Walk sneak;
    sneak.Go(60, 50.f);
    const float up = sneak.Up();
    REQUIRE(up <= 50 * 50.f);
    REQUIRE(up > 50 * 50.f - 200.f);

    // Whoever held one spot for minutes gets up there, whatever is around them. The way to it may be closed by now.
    Walk stand;
    stand.Go(10, 370.f);
    stand.Go(200, 0.f);
    stand.Enemy = 3700.f;
    REQUIRE(stand.Up() == 3700.f);
}

TEST_CASE("Enemies make a player get up only a little further back", "[gardner.respawn]")
{
    // The enemy stands where the player was ten seconds ago. A few steps before is enough.
    Walk walk;
    walk.Go(40, 150.f);
    walk.Enemy = 30 * 150.f;
    REQUIRE(walk.Up() == 27 * 150.f);

    // Somebody slow comes to a new point every eight seconds. Two of them count, the second is the better one, and the
    // still better third was left too long ago.
    Walk slow;
    slow.Go(160, 16.f);
    slow.Enemy = 2400.f;
    REQUIRE(slow.Up() == 136 * 16.f);
    // An enemy behind them makes the way back worse.
    for (const float enemy : {1900.f, 1950.f, 2100.f})
    {
        Walk behind;
        behind.Go(160, 16.f);
        behind.Enemy = enemy;
        REQUIRE(behind.Up() == 144 * 16.f);
    }

    // They rode here, swam here or were led here by a scene. The way before that was left as long ago as that took.
    for (const int ride : {5, 60})
    {
        Walk far;
        far.Go(10, 370.f);
        const float mounted = far.Here.X;
        far.Go(ride, 100.f, 0.f, false);
        far.Go(1, 100.f);
        const float dismounted = far.Here.X;
        far.Go(12, 0.f);
        far.Enemy = dismounted;
        REQUIRE(far.Up() == (ride == 5 ? mounted : dismounted));
    }
}

TEST_CASE("Nobody gets up in the air, in water or in a place they have left", "[gardner.respawn]")
{
    // Ten seconds ago this player was still in the lift.
    Walk lift;
    lift.Go(20, 370.f);
    lift.Go(10, 0.f, 50.f);
    lift.Go(10, 370.f);
    REQUIRE(lift.Up() == 7400.f);
    REQUIRE(lift.Here.Z == 0.f);

    // A fall is no way either, but it does not make them forget where they came from.
    Walk fall;
    fall.Go(20, 370.f);
    fall.Go(4, 200.f, -2000.f);
    fall.Go(1, 0.f);
    REQUIRE(fall.Up() == 15 * 370.f);
    REQUIRE(fall.Here.Z == 0.f);

    Walk swim;
    swim.Go(20, 370.f);
    swim.Go(60, 100.f, 0.f, false);
    REQUIRE(swim.Up() == 7400.f);

    Walk door;
    door.Go(30, 370.f);
    REQUIRE(door.Up(8) == kNowhere);
    door.Place = 8;
    door.Go(1, 370.f);
    const float inside = door.Here.X;
    door.Go(30, 0.f);
    REQUIRE(door.Up(7) == kNowhere);
    REQUIRE(door.Up(8) == inside);
    // Every cell has heights of its own. Coming through a door is no ride in a lift.
    Walk stairs;
    stairs.Go(30, 370.f);
    stairs.Place = 8;
    stairs.Go(1, 100.f, 6000.f);
    REQUIRE(stairs.Up(8) == 30 * 370.f + 100.f);

    // A script sets them down elsewhere in the same place.
    Walk script;
    script.Go(30, 370.f);
    script.Go(1, 5000.f);
    const float there = script.Here.X;
    script.Go(5, 100.f);
    REQUIRE(script.Up() == there);
}

TEST_CASE("A player who came in just now gets up where they came in", "[gardner.respawn]")
{
    Walk early;
    early.Go(5, 370.f);
    REQUIRE(early.Up() == 0.f);
    early.Go(8, 0.f);
    REQUIRE(early.Up() == 0.f);
    early.Go(3, 100.f);
    REQUIRE(early.Up() == 0.f);

    // Not before they stood there on their own feet
    Walk scene;
    scene.Place = 8;
    scene.Go(20, 10.f, 0.f, false);
    REQUIRE(scene.Up(8) == kNowhere);
    scene.Go(1, 10.f);
    const float first = scene.Here.X;
    scene.Go(3, 100.f);
    REQUIRE(scene.Up(8) == first);
}

TEST_CASE("A player struck down again at once gets up further back", "[gardner.respawn]")
{
    Walk trap;
    trap.Go(300, 370.f);
    float last = trap.Up();
    REQUIRE(last == 290 * 370.f);
    // The way is only so long. At the end of it is where they came in.
    int times = 0;
    for (; last > 0.f; ++times)
    {
        trap.Go(3, 0.f);
        const float up = trap.Up();
        REQUIRE(up < last);
        last = up;
    }
    REQUIRE(times > 30);
    REQUIRE(times <= 64);
    trap.Go(3, 0.f);
    REQUIRE(trap.Up() == 0.f);

    // Somebody who gets on from there for a while makes a new way.
    trap.Go(30, 370.f);
    REQUIRE(trap.Up() == 20 * 370.f);
}

TEST_CASE("A player gets up only where the ground is loaded", "[gardner.respawn]")
{
    Walk ride;
    ride.Go(30, 370.f);
    ride.LoadedFrom = 25 * 370.f;
    REQUIRE(ride.Up() == kNowhere);
    ride.LoadedFrom = 0.f;
    REQUIRE(ride.Up() == 20 * 370.f);

    // A long way does not make for a long search.
    Walk far;
    far.Go(20000, 370.f);
    far.LoadedFrom = 1e9f;
    REQUIRE(far.Up() == kNowhere);
    REQUIRE(far.Asked <= 65);
}
