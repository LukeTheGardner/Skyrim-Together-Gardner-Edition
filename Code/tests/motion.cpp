#include <Gardner/Motion.h>
#include <Gardner/Combat.h>
#include <Gardner/Recovery.h>
#include <Gardner/Travel.h>
#include <Gardner/NpcHealth.h>
#include <Gardner/Routine.h>
#include <Gardner/Arrival.h>
#include <Gardner/PlayerArrival.h>
#include <Gardner/Encounter.h>
#include <catch2/catch.hpp>
#include <algorithm>
#include <cmath>
#include <string_view>
#include <set>
#include <vector>
#include <limits>

TEST_CASE("Only the newest valid movement sample can replace server state", "[gardner.motion]")
{
    using namespace Gardner;
    REQUIRE(ClassifySample(10000, 9999, 9900, false) == Sample::Current);
    REQUIRE(ClassifySample(10000, 9900, 9999, true) == Sample::PlaybackOnly);
    REQUIRE(ClassifySample(10000, 9900, 9999, false) == Sample::Drop);
    REQUIRE(ClassifySample(10000, 9900, 9900, true) == Sample::Drop);
    REQUIRE(ClassifySample(10000, 5000, 8000, true) == Sample::Drop);
    REQUIRE(ClassifySample(10000, 4000, 0, true) == Sample::Drop);
    REQUIRE(ClassifySample(10000, UINT64_MAX, 0, true) == Sample::Drop);
    REQUIRE(ClassifySample(10000, 10000, 0, true) == Sample::Current);
    REQUIRE(ClassifySample(10000, 10000 + kMaxLead, 0, true) == Sample::Current);
    REQUIRE(ClassifySample(10000, 10001 + kMaxLead, 0, true) == Sample::Drop);
    REQUIRE(ValidPose(1048575.f, -1048575.f, 0.f, -3.f, 1.f, 0.f));
    REQUIRE_FALSE(ValidPose(1048576.f, 0.f, 0.f, 0.f, 0.f, 0.f));
    REQUIRE_FALSE(ValidPose(0.f, std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f, 0.f, 0.f));
    REQUIRE_FALSE(ValidPose(0.f, 0.f, 0.f, 0.f, std::numeric_limits<float>::infinity(), 0.f));
    REQUIRE_FALSE(ValidPose(0.f, 0.f, 0.f, 0.f, 0.f, std::numeric_limits<float>::quiet_NaN()));
}

TEST_CASE("One late time message neither stops nor turns back the time of a game", "[gardner.motion]")
{
    constexpr double cFrame = 16.0, cStart = 1'000'000.0;
    // The clock of the network layer follows every message within a second. The one at 20 seconds comes late, the next is right.
    const auto clock = [=](double aNow, double aLate)
    {
        const double wrong = std::clamp((aNow - 20000.0) / 1000.0, 0.0, 1.0) - std::clamp((aNow - 30000.0) / 1000.0, 0.0, 1.0);
        return static_cast<uint64_t>(cStart + aNow - aLate * wrong);
    };
    for (const double late : {0.0, 50.0, 300.0, 600.0, 1000.0})
    {
        Gardner::SteadyTick time;
        uint64_t last = 0;
        for (double now = 0.0; now < 60000.0; now += cFrame)
        {
            const auto tick = static_cast<uint64_t>(time.Read(now, clock(now, late)));
            time.Keep(now, clock(now, late));
            REQUIRE(static_cast<uint64_t>(time.Value) == tick);
            REQUIRE(std::abs(static_cast<double>(tick) - cStart - now) <= 25.0);
            if (last)
                REQUIRE(tick >= last + 15);
            last = tick;
        }
    }
}

TEST_CASE("The time of a game follows the server wherever it has to", "[gardner.motion]")
{
    Gardner::SteadyTick time;
    // No server yet, then its first message
    for (double now = 499800.0; now <= 500000.0; now += 20.0)
    {
        REQUIRE(time.Read(now, 0) == 0.0);
        time.Keep(now, 0);
    }
    REQUIRE(time.Read(500016.0, 9000000) == 9000000.0);
    time.Keep(500016.0, 9000000);
    // A first message that was late itself is made up for at once.
    REQUIRE(time.Read(500032.0, 9000700) == 9000700.0);
    // The game stood still for eight seconds.
    REQUIRE(time.Read(508016.0, 9008000) == 9008000.0);
    // Ahead by more than a sample may be: the others take nothing any more, so the clock counts.
    REQUIRE(time.Read(500016.0, 9000000 - Gardner::kMaxLead) == 9000000.0);
    REQUIRE(time.Read(500016.0, 9000000 - Gardner::kMaxLead - 1) == 9000000.0 - Gardner::kMaxLead - 1);
    // A clock that is only a little behind is met half a minute later.
    REQUIRE(time.Read(530016.0, 9030000 - 60) == Approx(9030000.0 - 60).margin(1.0));
    REQUIRE(time.Read(531016.0, 9031000 - 60) == 9031000.0 - 60);
    // Without a connection there is no time.
    REQUIRE(time.Read(500032.0, 0) == 0.0);
}

TEST_CASE("Travel consumes one request and waits for a stable destination", "[gardner.motion]")
{
    using namespace std::chrono_literals;
    Gardner::Travel travel;
    const Gardner::SessionBoundary::Stamp first{1, 2}, next{2, 2};
    const auto now = Gardner::Travel::Time{} + 1s;
    const auto ticket = travel.Begin(now, 7, first);
    REQUIRE(ticket != 0);
    REQUIRE_FALSE(travel.Begin(now + 300ms, 7, first));
    REQUIRE_FALSE(travel.Consume(now + 400ms, ticket + 1, 7, first));
    REQUIRE(travel.Consume(now + 500ms, ticket, 7, first));
    REQUIRE_FALSE(travel.Consume(now + 600ms, ticket, 7, first));
    using Stand = Gardner::Travel::Stand;
    travel.Moving(now + 500ms, 8, {7, 0.f, 0.f, 0.f}, {8, 0.f, 0.f, 0.f}, 200);
    REQUIRE_FALSE(travel.Begin(now + 5s, 8, first));
    using Result = Gardner::Travel::Result;
    REQUIRE(travel.Poll(now + 5s, Stand::There, first) == Result::Waiting);
    REQUIRE(travel.Poll(now + 5500ms, Stand::Busy, first) == Result::Waiting);
    REQUIRE(travel.Poll(now + 6s, Stand::There, first) == Result::Waiting);
    REQUIRE(travel.TakeFare() == 0);
    REQUIRE(travel.Poll(now + 7s, Stand::There, first) == Result::Arrived);
    REQUIRE(travel.TakeFare() == 200);
    REQUIRE(travel.TakeFare() == 0);
    REQUIRE(travel.Poll(now + 7500ms, Stand::There, first) == Result::Waiting);
    const auto second = travel.Begin(now + 8s, 8, first);
    REQUIRE(second > ticket);
    REQUIRE_FALSE(travel.Consume(now + 9s, second, 8, next));
    const auto third = travel.Begin(now + 12s, 8, next);
    REQUIRE(third > second);
    REQUIRE_FALSE(travel.Consume(now + 13s, third, 9, next));
    REQUIRE(travel.Begin(now + 16s, 8, next));
    REQUIRE(travel.Poll(now + 20s, Stand::Elsewhere, next) == Result::Timeout);
    REQUIRE_FALSE(travel.Consume(now + 21s, travel.Sequence, 8, next));
    REQUIRE(Gardner::FreshDestination(2500, 500));
    REQUIRE_FALSE(Gardner::FreshDestination(2500, 499));
    REQUIRE_FALSE(Gardner::FreshDestination(2500, 0));
    REQUIRE_FALSE(Gardner::FreshDestination(2500, 2501));
}

TEST_CASE("Only consecutive current upright readings release a downed NPC", "[gardner.motion]")
{
    using namespace Gardner;
    Recovery remote;
    REQUIRE_FALSE(remote.Observe(1, 100, NpcCondition::Down, 0.f));
    REQUIRE(remote.Holding(1, 100));
    REQUIRE_FALSE(remote.Holding(2, 100));
    REQUIRE_FALSE(remote.Holding(1, 3101));
    REQUIRE_FALSE(remote.Observe(1, 150, NpcCondition::Standing, 40.f));
    REQUIRE_FALSE(remote.Observe(1, 220, NpcCondition::Standing, 41.f));
    REQUIRE(remote.Holding(1, 220));
    REQUIRE(remote.Observe(1, 400, NpcCondition::Standing, 42.f));
    REQUIRE_FALSE(remote.Holding(1, 400));
    REQUIRE_FALSE(remote.Observe(2, 650, NpcCondition::Standing, 42.f));
    REQUIRE_FALSE(remote.Observe(2, 900, NpcCondition::Standing, 0.f));
    REQUIRE_FALSE(remote.Observe(2, 1150, NpcCondition::Standing, 42.f));
    REQUIRE_FALSE(remote.Observe(2, 1400, NpcCondition::Standing, std::numeric_limits<float>::quiet_NaN()));
    REQUIRE_FALSE(remote.Observe(2, 1550, NpcCondition::Standing, 40.f));
    REQUIRE_FALSE(remote.Observe(2, 4551, NpcCondition::Standing, 40.f));
    REQUIRE_FALSE(remote.Observe(2, 500, NpcCondition::Standing, 40.f));
    REQUIRE_FALSE(remote.Observe(2, 750, NpcCondition::Down, 1.f));
    REQUIRE_FALSE(remote.Observe(2, 950, NpcCondition::Standing, 2.f));
    REQUIRE(remote.Observe(2, 1150, NpcCondition::Standing, 3.f));
    // A fall seen only on the observing side starts a separate window.
    remote.TrackBody(true);
    REQUIRE_FALSE(remote.Confirmed);
    REQUIRE_FALSE(remote.Observe(2, 1450, NpcCondition::Standing, 8.f, true));
    remote.TrackBody(true);
    REQUIRE_FALSE(remote.Observe(2, 1599, NpcCondition::Standing, 8.f, true));
    REQUIRE(remote.Observe(2, 1600, NpcCondition::Standing, 8.f, true));
    remote.TrackBody(false);
    REQUIRE_FALSE(remote.Observe(2, 1850, NpcCondition::Standing, 9.f, true));
    REQUIRE_FALSE(remote.Observe(2, 1950, NpcCondition::Unknown, 0.f, true));
    REQUIRE_FALSE(remote.Observe(2, 2150, NpcCondition::Standing, 10.f, true));
    REQUIRE(remote.Observe(2, 2450, NpcCondition::Standing, 10.f, true));
    VitalPulse adopted;
    adopted.Impact(100);
    REQUIRE(adopted.Due(100, false, false));
    VitalPulse owner;
    REQUIRE_FALSE(owner.Due(100, false, false));
    owner.Impact(200);
    REQUIRE(owner.Due(200, false, false));
    REQUIRE_FALSE(owner.Due(250, false, false));
    REQUIRE(owner.Due(450, false, false));
    REQUIRE_FALSE(owner.Due(2201, false, false));
    REQUIRE(owner.Due(2250, true, false));
    REQUIRE(owner.Due(2260, false, false));
    REQUIRE(owner.Due(2510, false, false));
    REQUIRE_FALSE(owner.Due(6000, false, false));
    REQUIRE(owner.Due(6000, false, true));
}

TEST_CASE("A calm owner ends an observer's leftover fight", "[gardner.motion]")
{
    Gardner::ObserverFight fight;
    REQUIRE_FALSE(fight.Settle(true, true, false, false, 1000));
    REQUIRE_FALSE(fight.Settle(true, true, false, false, 10999));
    REQUIRE(fight.Settle(true, true, false, false, 11000));
    REQUIRE_FALSE(fight.Settle(true, true, false, false, 12000));
    REQUIRE_FALSE(fight.Settle(true, true, true, false, 23000));  // the owner drew
    REQUIRE_FALSE(fight.Settle(true, true, false, false, 24000)); // starts over
    REQUIRE_FALSE(fight.Settle(true, true, false, true, 35000));  // struck again
    fight = {0, 3};
    REQUIRE_FALSE(fight.Settle(true, true, false, false, 1000));
    REQUIRE_FALSE(fight.Settle(true, true, false, false, 60000)); // bounded

    // A fight with anybody else ends sooner and as often as it takes.
    fight = {};
    for (uint64_t now = 1000; now != 21000; now += 5000)
    {
        REQUIRE_FALSE(fight.Settle(true, false, false, false, now));
        REQUIRE_FALSE(fight.Settle(true, false, false, false, now + 1999));
        REQUIRE(fight.Settle(true, false, false, false, now + 2000));
        REQUIRE_FALSE(fight.Settle(false, false, false, false, now + 3000));
    }
    REQUIRE(fight.Ended == 0);
    REQUIRE_FALSE(fight.Settle(true, false, true, false, 90000)); // the owner's is really in a fight
    REQUIRE_FALSE(fight.Settle(true, false, true, false, 99000));
}

TEST_CASE("A fight that a copy begins again at once ends less and less often", "[gardner.motion]")
{
    // The game looks once a second. A guard whose fight is ended has the next one by the time it looks again.
    const auto ends = [](Gardner::ObserverFight& fight, uint64_t from, uint64_t to, uint64_t pause)
    {
        std::vector<uint64_t> times;
        for (uint64_t now = from; now <= to; now += 1000)
        {
            const bool fighting = times.empty() || now >= times.back() + pause;
            if (fight.Settle(fighting, false, false, false, now))
                times.push_back(now);
        }
        return times;
    };
    Gardner::ObserverFight fight;
    REQUIRE(ends(fight, 1000, 135000, 1000) == std::vector<uint64_t>{3000, 8000, 17000, 34000, 67000, 100000, 133000});
    // Two looks are still at once.
    fight = {};
    REQUIRE(ends(fight, 1000, 41000, 2000) == std::vector<uint64_t>{3000, 9000, 19000, 37000});
    // One that comes later is another one.
    fight = {};
    REQUIRE(ends(fight, 1000, 21000, 3000) == std::vector<uint64_t>{3000, 8000, 13000, 18000});
    // So is one after the owner's own.
    fight = {};
    REQUIRE(ends(fight, 1000, 20000, 1000).size() == 3);
    for (uint64_t now = 21000; now != 25000; now += 1000)
        REQUIRE_FALSE(fight.Settle(true, false, true, false, now));
    REQUIRE_FALSE(fight.Settle(true, false, false, false, 25000));
    REQUIRE(fight.Settle(true, false, false, false, 27000));
    // A fight with this player keeps its ten seconds and its three times.
    fight = {};
    std::vector<uint64_t> times;
    for (uint64_t now = 1000; now != 200000; now += 1000)
        if (fight.Settle(true, true, false, false, now))
            times.push_back(now);
    REQUIRE(times == std::vector<uint64_t>{11000, 22000, 33000});
}

TEST_CASE("A copy that goes for this player says so after a second", "[gardner.motion]")
{
    Gardner::ObserverFight fight;
    REQUIRE_FALSE(fight.Unanswered(true, false, 1000));
    REQUIRE_FALSE(fight.Unanswered(true, false, 1999));
    REQUIRE(fight.Unanswered(true, false, 2000));
    REQUIRE(fight.Unanswered(true, false, 60000)); // until somebody does something about it
    REQUIRE_FALSE(fight.Unanswered(false, false, 60500));
    REQUIRE_FALSE(fight.Unanswered(true, false, 61000)); // starts over
    REQUIRE_FALSE(fight.Unanswered(true, true, 90000)); // an open map
    REQUIRE_FALSE(fight.Unanswered(true, false, 90999));
    REQUIRE(fight.Unanswered(true, false, 91000));
    REQUIRE_FALSE(fight.Unanswered(true, false, 500)); // a clock that was set
    REQUIRE_FALSE(fight.Unanswered(true, false, 0));

    // It does not touch the other count, which ends a fight that nobody answers.
    fight = {};
    for (uint64_t now = 1000; now != 11000; now += 1000)
    {
        REQUIRE(fight.Unanswered(true, false, now) == (now >= 2000));
        REQUIRE_FALSE(fight.Settle(true, true, false, false, now));
    }
    REQUIRE(fight.Settle(true, true, false, false, 11000));
}

TEST_CASE("A copy without the weapon of its owner's one is told again", "[gardner.motion]")
{
    Gardner::CopyWatch watch;
    std::vector<uint64_t> told;
    for (uint64_t now = 1000; now != 101000; now += 500)
        if (watch.DrawAgain(true, false, now))
            told.push_back(now);
    REQUIRE(told == std::vector<uint64_t>{5000, 13000, 29000}); // and then no more
    REQUIRE_FALSE(watch.DrawAgain(true, true, 101000)); // has it by now
    REQUIRE_FALSE(watch.DrawAgain(true, false, 102000));
    REQUIRE_FALSE(watch.DrawAgain(true, false, 200000));
    REQUIRE_FALSE(watch.DrawAgain(false, false, 200500)); // the next fight
    REQUIRE_FALSE(watch.DrawAgain(true, false, 201000));
    REQUIRE_FALSE(watch.DrawAgain(true, false, 204999));
    REQUIRE(watch.DrawAgain(true, false, 205000));
    REQUIRE_FALSE(watch.DrawAgain(true, false, 1000)); // a clock that was set
    // The first tries belong to the news itself. A weapon that comes out meanwhile ends it.
    watch = {};
    for (uint64_t now = 1000; now != 61000; now += 500)
        REQUIRE_FALSE(watch.DrawAgain(true, now % 4000 >= 3500, now));

    REQUIRE(watch.Stands(0.f, 0.f, 0.f, 1000) == 0);
    REQUIRE(watch.Stands(10.f, 10.f, 0.f, 4000) == 3000);
    REQUIRE(watch.Stands(20.f, 0.f, 0.f, 4500) == 0);
    REQUIRE(watch.Stands(20.f, 0.f, 0.f, 9500) == 5000);
    REQUIRE(watch.Stands(20.f, 0.f, 0.f, 500) == 0);
}

TEST_CASE("Sub-point hits preserve their sum and die with the old simulation", "[gardner.motion]")
{
    using namespace Gardner;
    GuestDamage damage;
    SessionBoundary::Stamp first{1,2};
    REQUIRE(damage.Add(1, 1000, first, -0.125f) == -0.125f);
    float total = -0.125f;
    for (uint64_t i = 1; i <= 144; ++i)
        total += damage.Add(1, 1000 + 7 * i, first, -0.125f);
    total += damage.Drain(1, 2200, first);
    REQUIRE(total == -18.125f);
    REQUIRE(damage.Drain(1, 2200, first) == 0.f);
    REQUIRE(damage.Add(1, 2201, first, -0.5f) == 0.f);
    REQUIRE(damage.Drain(1, 2202, first, true) == -0.5f);
    REQUIRE(damage.Add(1, 2203, first, -0.5f) == 0.f);
    REQUIRE(damage.Drain(2, 2500, first) == 0.f);
    REQUIRE(damage.Add(2, 2600, first, -0.5f) == -0.5f);
    REQUIRE(damage.Add(2, 2601, first, -0.5f) == 0.f);
    REQUIRE(damage.Drain(2, 2751, {2, 2}) == 0.f);
    REQUIRE(damage.Add(2, 2800, first, 0.5f) == 0.f);
    REQUIRE(damage.Add(2, 2801, first, -3.f) == 0.f);
    REQUIRE(damage.Drain(2, 3100, first) == 0.f);
}

TEST_CASE("Continuing walk cycles settle only after stationary fresh samples", "[gardner.motion]")
{
    using namespace Gardner;
    StationaryStride stride;
    REQUIRE_FALSE(stride.Observe(100, 0, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(500, 1, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(999, -1, 0, 0, true));
    REQUIRE(stride.Observe(1000, 2, 1, 0, true));
    REQUIRE_FALSE(stride.Observe(1100, 8, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(2000, 8, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(2300, 8, 0, 0, false));
    REQUIRE_FALSE(stride.Observe(2450, 8, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(2000, 0, 0, 0, true));
    for (uint64_t i = 1; i <= 15; ++i)
        REQUIRE_FALSE(stride.Observe(2000 + 100 * i, static_cast<float>(i), 0, 0, true));
    // The owner opens a menu, and everybody they run stands there in mid-step. The first step afterwards counts.
    REQUIRE_FALSE(stride.Observe(4100, 50, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(4300, 50, 0, 0, true));
    REQUIRE(stride.Observe(4500, 50, 0, 0, true));
    REQUIRE(stride.Observe(4900, 50, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(5000, 51, 0, 0, true));
    REQUIRE_FALSE(stride.Observe(5100, 59, 0, 0, true));
    // Short steps before the end make no difference.
    for (uint64_t i = 0; i <= 10; ++i)
        REQUIRE_FALSE(stride.Observe(5200 + 30 * i, 60.f + 2.4f * static_cast<float>(i), 0, 0, true));
    REQUIRE_FALSE(stride.Observe(5890, 84, 0, 0, true));
    REQUIRE(stride.Observe(5900, 84, 0, 0, true));
    // Whoever pushes against a wall goes on doing so. A small step to the side is no walk yet.
    for (uint64_t i = 0; i <= 20; ++i)
        REQUIRE(stride.Observe(6000 + 100 * i, static_cast<float>(100 + i % 2 * 5), 0, 0, true) == (i >= 9));
    Routine routine;
    routine.Adopted = true;
    for (unsigned t = 100; t <= 2200; t += 100)
        routine.Observe(t, 0, 0, 0, false, true);
    REQUIRE(routine.Checked);
    REQUIRE_FALSE(routine.Observe(6000, 300, 0, 0, true, true));
    REQUIRE(routine.Checked);
    REQUIRE_FALSE(routine.Observe(40000, 300, 0, 0, true, true));
    REQUIRE_FALSE(routine.Checked);
    REQUIRE_FALSE(routine.Adopted);
}

TEST_CASE("A frozen walk ends in the legs as well and begins again", "[gardner.motion]")
{
    const auto told = [](const char* apEvent) { return std::string_view(apEvent ? apEvent : ""); };
    Gardner::Halt halt;
    REQUIRE(told(halt.Set(false, true)).empty());
    REQUIRE(told(halt.Set(true, true)) == "moveStop");
    REQUIRE(told(halt.Set(true, true)).empty());
    REQUIRE(told(halt.Set(false, true)) == "moveStart");
    REQUIRE(told(halt.Set(false, true)).empty());
    REQUIRE(told(halt.Set(true, true)) == "moveStop");
    REQUIRE(told(halt.Set(false, false)).empty()); // Stopped on their own meanwhile
    REQUIRE(told(halt.Set(false, true)).empty());
}

TEST_CASE("Whoever is taken over at work gets up before walking", "[gardner.motion]")
{
    constexpr uint32_t Turn = 0x959FC, Forward = 0x5EDC9, Idle = 0x13002;
    // Nobody whom this game has run from the start is touched.
    Gardner::Rise own;
    for (uint64_t t = 100; t < 5000; t += 100)
        REQUIRE_FALSE(own.Observe(t, true, Turn));
    // She turns before the forge, and now and then something else is tried.
    Gardner::Rise rise{0, 0, false};
    unsigned freed{};
    uint64_t at{};
    for (uint64_t t = 100; t < 5000; t += 100)
        if (rise.Observe(t, true, t % 300 ? Turn : Idle))
        {
            ++freed;
            at = t;
        }
    REQUIRE(freed == 1);
    REQUIRE(at == 1000);
    // Whoever goes on working is left alone, and so is a single step on the way out.
    rise = {0, 0, false};
    for (uint64_t t = 100; t < 5000; t += 100)
        REQUIRE_FALSE(rise.Observe(t, true, Idle));
    REQUIRE_FALSE(rise.Observe(5000, true, Forward));
    REQUIRE_FALSE(rise.Observe(9000, true, Forward));
    REQUIRE_FALSE(rise.Observe(9100, false, Forward));
    // Back on their own feet they are like everybody else.
    for (uint64_t t = 9200; t < 12000; t += 100)
        REQUIRE_FALSE(rise.Observe(t, true, Turn));
    for (const uint32_t action : {0x5EDC9u, 0x5EDCCu, 0x5EDCDu, 0x5EDCEu, 0x959F8u, 0x959FCu, 0x959FDu})
        REQUIRE(Gardner::Rise::Step(action));
    for (const uint32_t action : {0u, 0x13002u, 0x18BA8u, 0x7F8E3u, 0x959F9u, 0x959FEu, 0x5EDCAu, 0x5EDCBu})
        REQUIRE_FALSE(Gardner::Rise::Step(action));
}

TEST_CASE("An arrival hint is bounded by identity, session and the discovery window", "[gardner.motion]")
{
    using Check = Gardner::Arrival::Check;
    Gardner::Arrival hint{32, 4, 60, {2, 3}, 100};
    REQUIRE_FALSE(hint.Accepts(32, 3));
    REQUIRE_FALSE(hint.Accepts(32, 0));
    REQUIRE(hint.Accepts(32, 5));
    REQUIRE(hint.Poll(100, {2, 3}) == Check::Inspect);
    REQUIRE(hint.Poll(200, {2, 3}) == Check::Wait);
    REQUIRE(hint.Poll(350, {2, 3}) == Check::Inspect);
    REQUIRE(hint.Poll(351, {2, 4}) == Check::Drop);
    REQUIRE(hint.Poll(351, {3, 3}) == Check::Drop);
    for (uint64_t now = 600; now < 15100; now += 250)
        REQUIRE(hint.Poll(now, {2, 3}) == Check::Inspect);
    REQUIRE(hint.Poll(15100, {2, 3}) == Check::Drop);
    hint.Linked = true;
    REQUIRE(hint.Poll(15100, {2, 3}) == Check::Inspect);
    REQUIRE(hint.Poll(90, {2, 3}) == Check::Drop);
}

TEST_CASE("A loading screen does not count as time to appear", "[gardner.motion]")
{
    using Check = Gardner::Arrival::Check;
    // Somebody is announced at 100. The place is loaded at aFrom, and there may be another loading screen after a second.
    const auto until = [](uint64_t aFrom, uint64_t aAgain)
    {
        Gardner::Arrival hint{32, 4, 60, {2, 3}, 100};
        uint64_t now = aFrom;
        while (hint.Poll(now, {2, 3}) != Check::Drop)
            now += 250 + (now == aFrom + 1000 ? aAgain : 0);
        return now;
    };
    REQUIRE(until(100, 0) == 15100);
    REQUIRE(until(40000, 0) == 55000);
    REQUIRE(until(100, 40000) == 55100);
}

TEST_CASE("A stand-in is asked for once this player's own NPC had time to appear", "[gardner.motion]")
{
    // When the partner's one was announced at 100, this game looked at 200.
    const auto asked = [](bool aElsewhere, uint64_t aLeftAt = 0)
    {
        Gardner::Arrival hint{32, 4, 60, {2, 3}, 100};
        hint.LeftAt = aLeftAt;
        std::vector<uint64_t> times;
        for (uint64_t now = 200; hint.Poll(now, {2, 3}) != Gardner::Arrival::Check::Drop; now += 250)
            if (hint.AskStandIn(now, aElsewhere))
                times.push_back(now);
        return times;
    };
    REQUIRE(asked(true) == std::vector<uint64_t>{1200, 5200, 9200});
    REQUIRE(asked(false) == std::vector<uint64_t>{5200, 9200, 13200});
    // Their own one has just gone out of the door here. The partner's will as well.
    REQUIRE(asked(true, 90) == std::vector<uint64_t>{10200, 14200});

    // A cell that finishes loading in between settles it.
    Gardner::Arrival hint{32, 4, 60, {2, 3}, 100};
    REQUIRE_FALSE(hint.AskStandIn(200, false));
    REQUIRE_FALSE(hint.AskStandIn(1199, true));
    REQUIRE(hint.AskStandIn(1200, true));
}

TEST_CASE("One returning encounter actor needs continuous loaded positive samples", "[gardner.motion]")
{
    Gardner::TemporaryRevival check;
    REQUIRE_FALSE(check.Confirm(100, true, 1.f));
    REQUIRE_FALSE(check.Confirm(350, true, 1.f));
    REQUIRE_FALSE(check.Confirm(600, false, 20.f));
    REQUIRE_FALSE(check.Confirm(850, true, 1.f));
    REQUIRE_FALSE(check.Confirm(1100, true, 0.f));
    REQUIRE_FALSE(check.Confirm(1350, true, 2.f));
    REQUIRE_FALSE(check.Confirm(2100, true, 3.f));
    REQUIRE_FALSE(check.Confirm(2600, true, 4.f));
    REQUIRE_FALSE(check.Confirm(3100, true, 5.f));
    REQUIRE(check.Confirm(3600, true, 6.f));
    REQUIRE_FALSE(check.Confirm(3800, true, std::numeric_limits<float>::infinity()));
    REQUIRE_FALSE(check.Confirm(4100, true, 5.f));
    REQUIRE_FALSE(check.Confirm(1200, true, 5.f));
}

TEST_CASE("Pending players use fresh movement in the loaded destination only", "[gardner.motion]")
{
    Gardner::SessionBoundary boundary;
    Gardner::PlayerArrival pending;
    const auto here = boundary.Capture();
    pending.Session = here;
    pending.LastAttempt = 9001;
    REQUIRE_FALSE(pending.Ready(10001, here, 2, 0, true));
    REQUIRE_FALSE(pending.Observe(10000, 9999, 0, 0));
    REQUIRE(pending.Observe(10000, 9999, 2, 0));
    REQUIRE_FALSE(pending.Observe(10000, 9998, 3, 0));
    REQUIRE_FALSE(pending.Ready(10000, here, 2, 0, true));
    REQUIRE_FALSE(pending.Ready(10001, here, 3, 0, true));
    REQUIRE_FALSE(pending.Ready(10001, here, 2, 5, true));
    REQUIRE(pending.Ready(10001, here, 2, 0, false));
    REQUIRE_FALSE(pending.Ready(12000, here, 2, 0, true));
    REQUIRE(pending.Observe(12000, 11999, 7, 5));
    REQUIRE_FALSE(pending.Ready(12000, here, 8, 5, false));
    REQUIRE_FALSE(pending.Ready(12000, here, 8, 6, true));
    REQUIRE(pending.Ready(12000, here, 8, 5, true));
    boundary.ChangeLink();
    REQUIRE_FALSE(pending.Ready(12000, boundary.Capture(), 8, 5, true));
    boundary.SignalLoad();
    REQUIRE_FALSE(pending.Ready(12000, boundary.Capture(), 8, 5, true));
}

TEST_CASE("Repeated announcements cannot reset placement or recreate a live player", "[gardner.motion]")
{
    Gardner::PlayerArrival pending;
    for (unsigned i = 1; i <= 6; ++i)
    {
        const uint64_t now = i * 1000;
        REQUIRE(pending.Observe(now, now, i, 5));
        if (i >= 4)
        {
            if (i == 4 || i == 6)
                REQUIRE_FALSE(pending.Ready(now, pending.Session, 1, 5, true));
            pending.Hint = true;
        }
        REQUIRE(pending.Ready(now, pending.Session, 1, 5, true) == (i <= 5));
        if (i <= 5)
            REQUIRE(pending.TryPlace(now, i == 1));
        REQUIRE_FALSE(pending.TryPlace(now, true));
    }
    REQUIRE(pending.Observe(7000, 7000, 55, 0));
    REQUIRE(pending.Ready(7000, pending.Session, 55, 0, false));
    REQUIRE_FALSE(pending.Hint);
    REQUIRE(pending.TryPlace(7000, true));
}

TEST_CASE("Arrival waits for current post-door movement and tolerates exterior cell handoff", "[gardner.motion]")
{
    Gardner::PlayerArrival p;
    const auto session = p.Session;
    REQUIRE_FALSE(p.CanCreate(3000, true));
    REQUIRE(p.Observe(3100, 3220, 1, 0));
    REQUIRE_FALSE(p.CanCreate(3100, p.Nearby(3100, session, 2, 0, false)));
    REQUIRE(p.Observe(3200, 3320, 2, 0));
    REQUIRE_FALSE(p.CanCreate(3200, p.Nearby(3200, session, 2, 0, false)));
    REQUIRE_FALSE(p.Observe(3351, 3320, 2, 0));
    REQUIRE_FALSE(p.CanCreate(3351, true));
    REQUIRE(p.Observe(3400, 3520, 0, 4));
    REQUIRE_FALSE(p.CanCreate(3400, p.Nearby(3400, session, 5, 4, true)));
    REQUIRE_FALSE(p.Observe(3480, 3510, 2, 0));
    REQUIRE(p.Observe(3500, 3620, 6, 4));
    REQUIRE_FALSE(p.CanCreate(3500, true));
    REQUIRE_FALSE(p.Nearby(3600, session, 5, 4, false));
    REQUIRE(p.CanCreate(3600, p.Nearby(3600, session, 5, 4, true)));
    REQUIRE_FALSE(p.CanCreate(3650, true));
    REQUIRE(p.Observe(4600, 4720, 6, 4));
    REQUIRE(p.CanCreate(4600, true));
    REQUIRE(p.Observe(5600, 5720, 6, 4));
    REQUIRE(p.CanCreate(5600, true));
    REQUIRE(p.Observe(6600, 6720, 6, 4));
    REQUIRE_FALSE(p.CanCreate(6600, true));
    REQUIRE_FALSE(p.Nearby(8721, session, 5, 4, true));
}

TEST_CASE("Rediscovery requires fresh live movement and is bounded per lost player", "[gardner.motion]")
{
    const Gardner::SessionBoundary::Stamp here{3, 5}, other{3, 6};
    Gardner::PlayerRediscovery lost{4, 10000, 0, here};
    REQUIRE_FALSE(lost.Ask(10050, 10050, 4, here));
    REQUIRE_FALSE(lost.Ask(11000, 9999, 4, here));
    REQUIRE_FALSE(lost.Ask(11000, 11000, 5, here));
    REQUIRE_FALSE(lost.Ask(11000, 11000, 4, other));
    REQUIRE_FALSE(lost.Ask(11000, 13000, 4, here));
    REQUIRE(lost.Ask(11000, 10980, 4, here));
    REQUIRE_FALSE(lost.Ask(11500, 11500, 4, here));
    REQUIRE_FALSE(lost.Ask(14000, 11000, 4, here));
    REQUIRE(lost.Ask(14000, 13900, 4, here));
    REQUIRE_FALSE(lost.Ask(18000, 18000, 4, here));
    lost.Requests = 0;
    REQUIRE_FALSE(lost.Ask(30001, 30000, 4, here));
}

TEST_CASE("Recovery remembers only prior placed pursuers and disposition stays local", "[gardner.motion]")
{
    Gardner::GuardRecovery protection{100};
    for (auto id : {0u, 0xff000010u, 0x623u, 0x623u})
        protection.Remember(id);
    REQUIRE(protection.Count == 1);
    REQUIRE(protection.WasPursuing(0x623));
    REQUIRE_FALSE(protection.WasPursuing(0x624));
    REQUIRE_FALSE(protection.WasPursuing(0xff000010));
    REQUIRE(protection.Active(8099));
    REQUIRE_FALSE(protection.Active(8100));
    // Behavior, fame, the quest variables, favors, bribes, flattery, vendors and WaitingForPlayer. The numbers in between
    // are the bow speed, both charges, absorption, blindness, weapon speed, shouts, telekinesis and noise.
    const std::set<uint32_t> personal{0, 1, 2, 3, 4, 5, 60, 61, 68, 69, 70, 71, 72, 73, 74, 75, 76, 77, 79, 80, 81, 89, 90, 91, 93, 94, 95};
    for (uint32_t i = 0; i < 165; ++i)
        REQUIRE(Gardner::LocalDisposition(i) == personal.contains(i));
    REQUIRE_FALSE(Gardner::LocalDisposition(Gardner::kHealth));
}

TEST_CASE("Whoever is on their way walks, and does not glide", "[gardner.motion]")
{
    using Gardner::Legs;
    const auto begins = [](Legs& aLegs, uint64_t aFrom, uint64_t aTo, bool aWalking = true)
    {
        uint64_t at{}, times{};
        for (uint64_t now = aFrom; now < aTo; now += 10)
            if (aLegs.Observe(now, aWalking))
                at = now, ++times;
        REQUIRE(times <= 1);
        return at;
    };
    // Somebody appears who is walking already. Their game says nothing more about it.
    Legs legs;
    REQUIRE(begins(legs, 1000, 60000) == 1300);
    // A stop and a new start of the owner need no help, in either order with the steps themselves.
    legs.Played("moveStop");
    REQUIRE_FALSE(begins(legs, 60000, 62000, false));
    legs.Played("MoveStart");
    REQUIRE_FALSE(begins(legs, 62000, 90000));
    legs.Played("moveStop");
    REQUIRE_FALSE(begins(legs, 90000, 90250));
    legs.Played("moveStart");
    REQUIRE_FALSE(begins(legs, 90250, 99000));
    // The start is there a moment before the pose.
    legs.Played("moveStop");
    REQUIRE_FALSE(begins(legs, 99000, 103000, false));
    legs.Played("moveStart");
    REQUIRE_FALSE(begins(legs, 103000, 103200, false));
    REQUIRE_FALSE(begins(legs, 103200, 109000));
    // The stop is lost, and later the start as well.
    REQUIRE_FALSE(begins(legs, 109000, 109900, false));
    REQUIRE_FALSE(begins(legs, 109900, 110500));
    REQUIRE_FALSE(begins(legs, 110500, 111510, false));
    REQUIRE(begins(legs, 111510, 120000) == 111810);
    REQUIRE((Gardner::CoversGround(3.f, 33) && Gardner::CoversGround(20.f, 33)));
    REQUIRE_FALSE((Gardner::CoversGround(1.f, 33) || Gardner::CoversGround(500.f, 33) || Gardner::CoversGround(10.f, 0) || Gardner::CoversGround(100.f, 1500)));
    // Other moves say nothing about the legs.
    legs = {};
    legs.Played("attackStart");
    legs.Played("moveStartSneak");
    REQUIRE(begins(legs, 1000, 2000) == 1300);
}

TEST_CASE("Movement gives way once the line is a quarter of a second behind", "[gardner.motion]")
{
    // What the network layer sends at least and at most, in bytes a second
    for (const int rate : {128 * 1024, 1024 * 1024})
    {
        // Up to an eighth of a second everybody gets through, and in between it depends on the lot.
        int through{};
        for (uint32_t lot = 0; lot < 1260; ++lot)
        {
            REQUIRE_FALSE(Gardner::LineIsBehind(0, rate, lot));
            REQUIRE_FALSE(Gardner::LineIsBehind(rate / 8, rate, lot));
            REQUIRE(Gardner::LineIsBehind(rate / 4 + 1, rate, lot));
            REQUIRE(Gardner::LineIsBehind(Gardner::kLongestLine, rate, lot));
            through += !Gardner::LineIsBehind(rate * 3 / 16, rate, lot);
        }
        REQUIRE(through == 630);
    }
    // Nothing is known about a connection that has just ended.
    REQUIRE_FALSE(Gardner::LineIsBehind(0, 0, 0));
    STATIC_REQUIRE(Gardner::kLongestLine > 512 * 1024);
    REQUIRE(Gardner::LineHasRoom(0, Gardner::kLongestLine));
    REQUIRE(Gardner::LineHasRoom(Gardner::kLongestLine - 100, 100));
    REQUIRE_FALSE(Gardner::LineHasRoom(Gardner::kLongestLine - 100, 101));
    REQUIRE_FALSE(Gardner::LineHasRoom(int64_t{INT32_MAX} * 2, 1));
}
