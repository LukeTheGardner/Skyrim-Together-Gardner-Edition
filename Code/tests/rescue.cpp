#include <Gardner/Rescue.h>
#include <Gardner/Respawn.h>
#include <catch2/catch.hpp>
#include <limits>

TEST_CASE("Party rescue authorizes one nearby helper and only one paid application", "[gardner.rescue]")
{
    using namespace Gardner;
    using enum RescueAction;
    RescueSignal claim{Claim, 4, 0, 6, 99, 400, 8, 1, 3, 401, 6421, 31000};
    RescueDecision decision;
    decision.LastPulse = 1000;
    for (const uint32_t potion : {0x3EADDu, 0x3EADEu, 0x3EADFu, 0x3EAE3u, 0x39BE4u, 0x39BE5u})
        REQUIRE(RescuePotion(potion) < kRescuePotions.size());
    for (const uint32_t other : {0u, 0x669A3u, 0x10201Eu, 0x3EAE0u})
        REQUIRE(RescuePotion(other) == kRescuePotions.size());
    REQUIRE_FALSE(decision.NeedsHelper());
    REQUIRE(decision.Reserve(claim, 1100));
    REQUIRE(decision.NeedsHelper());
    REQUIRE_FALSE(decision.Reserve(claim, 1101));
    auto reply = claim;
    reply.Action = Spent;
    REQUIRE_FALSE(decision.Advance(reply, 1120));
    reply.Action = Armed;
    auto invalid = [&](RescueSignal message) { return !decision.Advance(message, 1150); };
    auto wrong = reply;
    ++wrong.Helper;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.Cycle;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.Actor;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.Epoch;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.Membership;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.HelperMembership;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.HelperEpoch;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.HelperActor;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.Deadline;
    REQUIRE(invalid(wrong));
    wrong = reply;
    ++wrong.Consent;
    REQUIRE(invalid(wrong));
    REQUIRE(decision.Advance(reply, 1200));
    REQUIRE(decision.Phase == Spend);
    REQUIRE_FALSE(decision.NeedsHelper());
    REQUIRE_FALSE(decision.Advance(reply, 1201));
    reply.Action = Standing;
    REQUIRE_FALSE(decision.Advance(reply, 1250));
    reply.Action = Spent;
    REQUIRE(decision.Advance(reply, 1300));
    REQUIRE(decision.Phase == Apply);
    REQUIRE_FALSE(decision.NeedsHelper());
    REQUIRE_FALSE(decision.Advance(reply, 1320));
    reply.Action = Standing;
    REQUIRE(decision.Advance(reply, 1500));
    REQUIRE(decision.Phase == Saved);
    REQUIRE_FALSE(decision.Advance(reply, 1520));
    REQUIRE_FALSE(decision.Reserve(claim, 1540));
}

TEST_CASE("Rescue expires before fade and cannot restart the death timer", "[gardner.rescue]")
{
    using namespace Gardner;
    using enum RescueAction;
    RescueSignal claim{Claim, 4, 0, 6, 99, 400, 8, 1, 3, 401, 6421, 31000};
    RescueDecision attempt;
    attempt.LastPulse = 1000;
    REQUIRE_FALSE(attempt.Reserve(claim, 999));
    REQUIRE_FALSE(attempt.Reserve(claim, 3001));
    attempt.LastPulse = 25000;
    REQUIRE_FALSE(attempt.Reserve(claim, 26000));
    REQUIRE(attempt.Reserve(claim, 25999));
    claim.Action = Armed;
    REQUIRE_FALSE(attempt.Advance(claim, 26000));
    attempt.LastPulse = 27500;
    REQUIRE_FALSE(attempt.Live(27999, claim.Deadline));
    REQUIRE_FALSE(attempt.Reserve(claim, 28000));
    using Step = RespawnCycle::Step;
    RespawnCycle death;
    REQUIRE(death.Advance(true, false) == Step::Begin);
    REQUIRE(death.Advance(false, false) == Step::Interrupted);
    REQUIRE(death.Sequence() == 0);
    REQUIRE(death.Advance(true, false) == Step::Begin);
    REQUIRE_FALSE(death.Handled());
    REQUIRE(death.Advance(true, true) == Step::Respawn);
    REQUIRE(death.Advance(true, true) == Step::Idle);
    REQUIRE(death.Handled());
    REQUIRE(death.Advance(false, false) == Step::Recovered);
    REQUIRE_FALSE(death.Handled());
    REQUIRE(death.Sequence() == 1);
}

TEST_CASE("Rescue dose and physical reach reject invalid samples", "[gardner.rescue]")
{
    using namespace Gardner;
    REQUIRE(RescueHealth(10.f) == 10.f);
    REQUIRE(RescueHealth(90.f) == 25.f);
    REQUIRE(RescueHealth(200.f) == 50.f);
    REQUIRE(RescueHealth(0.f) == 0.f);
    REQUIRE(RescueHealth(std::numeric_limits<float>::infinity()) == 0.f);
    REQUIRE(RescueHealth(std::numeric_limits<float>::quiet_NaN()) == 0.f);
    REQUIRE(RescueRange(40000.f));
    REQUIRE_FALSE(RescueRange(40001.f));
    REQUIRE_FALSE(RescueRange(-1.f));
    REQUIRE_FALSE(RescueRange(std::numeric_limits<float>::quiet_NaN()));
}
