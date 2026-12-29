#include <catch2/catch.hpp>

#include "../client/Systems/PlaybackClock.h"

#include <algorithm>
#include <cmath>
#include <random>
#include <vector>

namespace
{
constexpr double cFrameTime = 1000.0 / 60.0;
// Estimates settle within the sample window, only judge the clock after that
constexpr double cWarmup = PlaybackClock::cSampleWindow;

struct NetworkConditions
{
    // Like RunLocalUpdates, the owner sends on the first of its frames that is at least this long after its previous snapshot
    double SnapshotInterval = 30.0;
    // From then on the owner sends less often, like when an NPC leaves combat
    double SlowdownTime = 0.0;
    double SlowSnapshotInterval = 0.0;
    // The other way round, like when an NPC enters combat
    double SpeedupTime = 0.0;
    // The owner says which of its snapshots are of the slow kind, and goes on at the faster pace for so long after saying it
    bool Tells = false;
    double Notice = 0.0;
    double OwnerFrameTime = 1000.0 / 60.0;
    // Once it sends less often its frames can take another time, 0 for the same
    double SlowFrameTime = 0.0;
    // Each owner frame is up to this much shorter or longer
    double OwnerFrameJitter = 0.0;
    double Latency = 10.0;
    // Every snapshot is delayed by a uniformly random extra amount up to this
    double MaxJitter = 0.0;
    // The owner's clock reads this much more than the local one, the clock must not care
    uint64_t OwnerClockOffset = 1'000'000;
    // Our frame starting at HitchTime takes this much longer, snapshots keep arriving meanwhile
    double HitchTime = 0.0;
    double HitchLength = 0.0;
    double Duration = 10000.0;
    uint32_t Seed = 1;
};

struct SimulationResult
{
    // How far behind the owner the displayed tick is, network latency included
    double MaxDelay = 0.0;
    double MeanDelay = 0.0;
    // Frames that displayed a tick no snapshot had reached yet, i.e. that had to extrapolate
    size_t StarvedFrames = 0;
    // How far behind one second after the owner began to send more often
    double DelayAfterSpeedup = 0.0;
    double FinalDelay = 0.0;
    size_t Frames = 0;
    // Whether playback always advanced at close to real time speed, never jumped or ran backwards
    bool IsAlwaysSmooth = true;
};

// Snapshots are captured on the owner's frames, arrive after the network delay and are handled on the receiver's next frame
SimulationResult Simulate(const NetworkConditions& acConditions)
{
    struct InFlightSnapshot
    {
        double ArrivalTime;
        uint64_t CaptureTick;
        bool Calm;
    };

    std::mt19937 random(acConditions.Seed);
    std::uniform_real_distribution<double> jitter(0.0, acConditions.MaxJitter);
    std::uniform_real_distribution<double> frameJitter(-acConditions.OwnerFrameJitter, acConditions.OwnerFrameJitter);

    std::vector<InFlightSnapshot> snapshots;
    double lastCaptureTime = -acConditions.SnapshotInterval;
    for (double captureTime = 0.0; captureTime < acConditions.Duration;
         captureTime += (acConditions.SlowFrameTime > 0.0 && captureTime >= acConditions.SlowdownTime ? acConditions.SlowFrameTime : acConditions.OwnerFrameTime) + (acConditions.OwnerFrameJitter > 0.0 ? frameJitter(random) : 0.0))
    {
        const bool cIsCalm = acConditions.SlowSnapshotInterval > 0.0 && (acConditions.SpeedupTime > 0.0 ? captureTime < acConditions.SpeedupTime : captureTime >= acConditions.SlowdownTime);
        const bool cIsSlow = cIsCalm && (acConditions.SpeedupTime > 0.0 || captureTime >= acConditions.SlowdownTime + acConditions.Notice);
        if (captureTime - lastCaptureTime < (cIsSlow ? acConditions.SlowSnapshotInterval : acConditions.SnapshotInterval))
            continue;

        lastCaptureTime = captureTime;

        const double cArrivalTime = captureTime + acConditions.Latency + (acConditions.MaxJitter > 0.0 ? jitter(random) : 0.0);
        snapshots.push_back({cArrivalTime, acConditions.OwnerClockOffset + static_cast<uint64_t>(captureTime), cIsCalm && acConditions.Tells});
    }

    std::sort(snapshots.begin(), snapshots.end(), [](const auto& acLhs, const auto& acRhs) { return acLhs.ArrivalTime < acRhs.ArrivalTime; });

    PlaybackClock clock;
    SimulationResult result;
    size_t nextSnapshot = 0;
    uint64_t newestCaptureTick = 0;
    double totalDelay = 0.0;

    for (double now = 0.0; now < acConditions.Duration; now += cFrameTime)
    {
        if (now >= acConditions.HitchTime && now < acConditions.HitchTime + cFrameTime)
            now += acConditions.HitchLength;

        while (nextSnapshot < snapshots.size() && snapshots[nextSnapshot].ArrivalTime <= now)
        {
            // Stamped with when the network received it, not when this frame got to it
            clock.AddSample(snapshots[nextSnapshot].ArrivalTime, snapshots[nextSnapshot].CaptureTick, snapshots[nextSnapshot].Calm);
            newestCaptureTick = std::max(newestCaptureTick, snapshots[nextSnapshot].CaptureTick);
            ++nextSnapshot;
        }

        const double cPreviousRenderTick = clock.GetRenderTick();
        const double cDeltaTime = clock.Advance(now);

        if (!clock.IsRunning() || now < cWarmup)
            continue;

        const double cRenderTick = clock.GetRenderTick();
        const double cAdvanced = cRenderTick - cPreviousRenderTick;
        const double cMaxDeviation = cDeltaTime * PlaybackClock::cMaxRateAdjustment + 1e-6;
        if (std::abs(cAdvanced - cDeltaTime) > cMaxDeviation)
            result.IsAlwaysSmooth = false;

        const double cDelay = static_cast<double>(acConditions.OwnerClockOffset) + now - cRenderTick;
        result.MaxDelay = std::max(result.MaxDelay, cDelay);
        if (now < acConditions.SpeedupTime + 1000.0)
            result.DelayAfterSpeedup = cDelay;
        result.FinalDelay = cDelay;
        totalDelay += cDelay;

        if (cRenderTick > static_cast<double>(newestCaptureTick))
            ++result.StarvedFrames;

        ++result.Frames;
    }

    result.MeanDelay = result.Frames ? totalDelay / static_cast<double>(result.Frames) : 0.0;
    return result;
}
} // namespace

TEST_CASE("Playback clock", "[client.playback_clock]")
{
    SECTION("Stays well under the old fixed 300ms delay on a stable connection")
    {
        const auto result = Simulate({});

        REQUIRE(result.Frames > 0);
        REQUIRE(result.StarvedFrames == 0);
        REQUIRE(result.IsAlwaysSmooth);
        // 10ms latency + the gap between snapshots + safety margin
        REQUIRE(result.MeanDelay > 10.0);
        REQUIRE(result.MaxDelay < 90.0);
    }

    SECTION("Buffers more on a jittery connection and rarely runs out of snapshots")
    {
        NetworkConditions conditions;
        conditions.MaxJitter = 40.0;
        conditions.Duration = 30000.0;

        const auto result = Simulate(conditions);

        REQUIRE(result.IsAlwaysSmooth);
        REQUIRE(result.MeanDelay > Simulate({}).MeanDelay);
        REQUIRE(result.MaxDelay < 160.0);
        REQUIRE(static_cast<double>(result.StarvedFrames) < 0.05 * static_cast<double>(result.Frames));
    }

    SECTION("Plays low rate actors further behind instead of starving them")
    {
        NetworkConditions conditions;
        conditions.SnapshotInterval = 100.0;

        const auto result = Simulate(conditions);

        REQUIRE(result.StarvedFrames == 0);
        REQUIRE(result.IsAlwaysSmooth);
        REQUIRE(result.MaxDelay < 160.0);
    }

    SECTION("Quickly plays further behind when the owner starts sending less often")
    {
        NetworkConditions conditions;
        conditions.SlowdownTime = 5000.0;
        conditions.SlowSnapshotInterval = 100.0;

        const auto result = Simulate(conditions);

        REQUIRE(result.IsAlwaysSmooth);
        // Only the first longer gaps can't be foreseen, the window average alone would starve for seconds
        REQUIRE(result.StarvedFrames < 25);
    }

    SECTION("Does not run out of snapshots at the end of a fight that the owner has told of")
    {
        for (const double jitter : {0.0, 20.0, 40.0})
        {
            NetworkConditions conditions;
            conditions.SlowdownTime = 5000.0;
            conditions.SlowSnapshotInterval = 100.0;
            conditions.MaxJitter = jitter;
            const auto guessed = Simulate(conditions);
            conditions.Tells = true;
            conditions.Notice = 800.0;
            const auto told = Simulate(conditions);

            REQUIRE(told.IsAlwaysSmooth);
            REQUIRE(guessed.StarvedFrames >= 5);
            REQUIRE(told.StarvedFrames <= 2);
        }
    }

    SECTION("Nor if the owner's frame rate makes the longer gaps longer than usual")
    {
        // At 67 fps two frames are a little too short for a snapshot, so it takes three, and out of combat nine
        for (const double fps : {60.0, 66.0, 67.0, 72.0, 75.0, 90.0, 144.0})
        {
            NetworkConditions conditions;
            conditions.OwnerFrameTime = 1000.0 / fps;
            conditions.SlowdownTime = 5000.0;
            conditions.SlowSnapshotInterval = 3.0 * std::ceil(30.0 / conditions.OwnerFrameTime) * conditions.OwnerFrameTime - 1.0;
            conditions.Tells = true;
            conditions.Notice = 800.0;
            const auto told = Simulate(conditions);

            INFO(fps);
            REQUIRE(told.IsAlwaysSmooth);
            REQUIRE(told.StarvedFrames <= 2);
            REQUIRE(told.MaxDelay < 10.0 + 2.0 * conditions.SlowSnapshotInterval + 40.0);
        }
    }

    SECTION("Nor does it stay behind for good if the owner's game runs faster after the fight")
    {
        for (const double before : {20.0, 45.0, 50.0, 70.0})
            for (const double after : {60.0, 144.0})
            {
                NetworkConditions conditions;
                conditions.OwnerFrameTime = 1000.0 / before;
                conditions.SlowFrameTime = 1000.0 / after;
                conditions.SlowdownTime = 5000.0;
                conditions.SlowSnapshotInterval = 99.0;
                conditions.Tells = true;
                conditions.Notice = 800.0;
                const auto changed = Simulate(conditions);
                conditions.OwnerFrameTime = conditions.SlowFrameTime;
                const auto steady = Simulate(conditions);

                INFO(before << " then " << after);
                REQUIRE(changed.IsAlwaysSmooth);
                REQUIRE(changed.FinalDelay < steady.FinalDelay + 5.0);
            }
    }

    SECTION("Catches up at once when a fight begins")
    {
        for (const double jitter : {0.0, 20.0, 40.0})
        {
            NetworkConditions conditions;
            conditions.SpeedupTime = 5000.0;
            conditions.SlowSnapshotInterval = 100.0;
            conditions.MaxJitter = jitter;
            const auto guessed = Simulate(conditions);
            conditions.Tells = true;
            const auto told = Simulate(conditions);

            REQUIRE(told.IsAlwaysSmooth);
            REQUIRE(told.DelayAfterSpeedup < guessed.DelayAfterSpeedup - 20.0);
            REQUIRE(told.StarvedFrames <= guessed.StarvedFrames + 5);
        }
    }

    SECTION("Keeps up with a 60 fps owner whose frame times vary")
    {
        NetworkConditions conditions;
        conditions.OwnerFrameJitter = 2.0;
        conditions.Duration = 30000.0;

        const auto result = Simulate(conditions);

        REQUIRE(result.IsAlwaysSmooth);
        REQUIRE(static_cast<double>(result.StarvedFrames) < 0.01 * static_cast<double>(result.Frames));
        REQUIRE(result.MaxDelay < 90.0);
    }

    SECTION("Is not thrown off by a long frame on our side")
    {
        NetworkConditions conditions;
        conditions.HitchTime = 5000.0;
        conditions.HitchLength = 800.0;

        const auto result = Simulate(conditions);

        REQUIRE(result.IsAlwaysSmooth);
        REQUIRE(result.StarvedFrames == 0);
        // About the same as without the hitch
        REQUIRE(result.MaxDelay < Simulate({}).MaxDelay + 10.0);
    }

    SECTION("A long frame does not carry a catch-up past where playback should be")
    {
        // Playback starts with a conservative delay and speeds up a little once the second snapshot shows it can do with less
        PlaybackClock clock;
        double now = 0.0;
        uint64_t tick = 1000;
        clock.AddSample(now, tick);
        clock.Advance(now);

        now += 33.0;
        tick += 33;
        clock.AddSample(now, tick);
        clock.Advance(now);

        REQUIRE(clock.GetPlaybackRate() > 1.0);

        // Snapshots keep arriving during one long frame of ours
        while (now < 1000.0)
        {
            now += 33.0;
            tick += 33;
            clock.AddSample(now, tick);
        }
        clock.Advance(now);

        // Caught up exactly, rather than overshooting and having to slow down again
        REQUIRE(clock.GetPlaybackRate() == Approx(1.0).margin(0.01));
    }

    SECTION("Does not depend on the owner's clock matching ours")
    {
        NetworkConditions nearClock;
        NetworkConditions farClock;
        farClock.OwnerClockOffset = 1'712'345'678'901;

        REQUIRE(Simulate(nearClock).MeanDelay == Approx(Simulate(farClock).MeanDelay).margin(0.01));
    }

    SECTION("Jumps instead of crawling when the owner's timeline jumps")
    {
        PlaybackClock clock;
        double now = 0.0;
        uint64_t tick = 1000;
        for (; now < 1000.0; tick += 33, now += 33.0)
        {
            clock.AddSample(now, tick);
            clock.Advance(now);
        }

        // E.g. a new owner whose clock is far ahead of the previous one
        tick += 10000;
        clock.AddSample(now, tick);

        const double cRenderTick = clock.GetRenderTick();
        clock.Advance(now);

        REQUIRE(clock.GetPlaybackRate() == 1.0);
        REQUIRE(clock.GetRenderTick() - cRenderTick > 9000.0);
        REQUIRE(clock.GetRenderTick() < static_cast<double>(tick));
    }

    SECTION("Ignores duplicate snapshots")
    {
        PlaybackClock clock;
        REQUIRE(clock.AddSample(0.0, 1000));
        REQUIRE(clock.AddSample(33.0, 1033));
        REQUIRE_FALSE(clock.AddSample(40.0, 1033));

        REQUIRE(clock.GetSnapshotInterval() == Approx(33.0));
        REQUIRE(clock.GetJitter() == Approx(0.0));
    }
}
