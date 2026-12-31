#include <Gardner/GeneratedGates.h>
#include <Gardner/GeneratedPeople.h>
#include <Gardner/GeneratedStory.h>
#include <catch2/catch.hpp>
#include <map>
#include <set>

using namespace Gardner::Stuck;

namespace
{
constexpr uint32_t kReport = 0x35D5F, kBlade = 0x32926, kWall = 0x36192;

Sight Beside() { return {.Quest = kBlade, .Here = true}; }
}

TEST_CASE("The first cause that is true is the answer", "[gardner.stuck]")
{
    REQUIRE(Judge(Beside()) == Cause::Idle);
    REQUIRE(Judge({.Here = true, .Busy = true}) == Cause::Busy);
    REQUIRE((Judge({.Here = true, .Busy = true, .Waits = Wish::ShutDoor}) == Cause::Waits && Judge({.Here = true, .Busy = true, .Waits = Wish::ShutDoor, .Angry = true}) == Cause::Angry));
    REQUIRE((Judge({.Here = true, .Waits = Wish::Closer}) == Cause::Idle && Matters(Cause::Waits, true) && !Matters(Cause::Waits, false) && !MayNudge(Cause::Waits, false)));
    const auto with = [](auto... change) { auto sight = Beside(); (change(sight), ...); return Judge(sight); };
    const auto talk = [](Sight& arSight) { arSight.Talk = kReport; };
    const auto plan = [](Sight& arSight) { arSight.Plan = kReport; };
    const auto over = [](Sight& arSight) { arSight.Over = true; };
    const auto enemy = [](Sight& arSight) { arSight.Enemy = true; };
    const auto copy = [](Sight& arSight) { arSight.Copy = true; };
    const auto busy = [](Sight& arSight) { arSight.Busy = true; };
    const auto held = [](Sight& arSight) { arSight.Held = true; };
    const auto dead = [](Sight& arSight) { arSight.Dead = true; };
    const auto away = [](Sight& arSight) { arSight.Here = false; };
    const auto off = [](Sight& arSight) { arSight.Off = true; arSight.Here = false; };
    const auto twin = [](Sight& arSight) { arSight.Double = true; };
    const auto angry = [](Sight& arSight) { arSight.Angry = true; };
    REQUIRE(with(talk) == Cause::Talk);
    REQUIRE(with(talk, plan, copy) == Cause::Talk);
    // A plan of another quest keeps nobody from talking.
    REQUIRE(with(plan) == Cause::Idle);
    REQUIRE(with(plan, copy) == Cause::Copy);
    REQUIRE(with(over, dead) == Cause::Over);
    REQUIRE(with(over, talk) == Cause::Over);
    REQUIRE(with(enemy, busy) == Cause::Angry);
    REQUIRE(with(enemy, dead) == Cause::Dead);
    REQUIRE(with(copy) == Cause::Copy);
    REQUIRE(with(busy, talk) == Cause::Busy);
    REQUIRE(with(angry, busy) == Cause::Angry);
    REQUIRE(with(held, talk, copy, busy) == Cause::Held);
    REQUIRE(with(dead, held, away) == Cause::Dead);
    REQUIRE(with(dead, away, twin) == Cause::Double);
    REQUIRE(with(dead, twin) == Cause::Dead);
    REQUIRE(with(away, talk, plan) == Cause::Away);
    REQUIRE(with(off) == Cause::Off);
    REQUIRE(with(off, twin) == Cause::Double);
    REQUIRE(with(twin) == Cause::Idle); // Their own one is here as well.
    REQUIRE(with([](Sight& arSight) { arSight.Loading = true; }, dead) == Cause::Unknown);
    // The quest whose goal it is can't be in its own way.
    REQUIRE(with([](Sight& arSight) { arSight.Talk = arSight.Plan = kBlade; }) == Cause::Idle);
}

TEST_CASE("Nothing is done about anybody whom something holds", "[gardner.stuck]")
{
    for (int cause = 0; cause <= static_cast<int>(Cause::Over); ++cause)
    {
        const bool talk = static_cast<Cause>(cause) == Cause::Talk;
        REQUIRE(MayNudge(static_cast<Cause>(cause), true) == (static_cast<Cause>(cause) == Cause::Idle));
        REQUIRE(MayNudge(static_cast<Cause>(cause), false) == (static_cast<Cause>(cause) == Cause::Idle || talk));
        const bool passes = static_cast<Cause>(cause) == Cause::Idle || static_cast<Cause>(cause) == Cause::Busy || static_cast<Cause>(cause) == Cause::Unknown;
        const bool elsewhere = static_cast<Cause>(cause) == Cause::Off || static_cast<Cause>(cause) == Cause::Away || static_cast<Cause>(cause) == Cause::Over || static_cast<Cause>(cause) == Cause::Dead;
        REQUIRE(Matters(static_cast<Cause>(cause), true) == !passes);
        REQUIRE(Matters(static_cast<Cause>(cause), false) == (!passes && !elsewhere));
    }
}

TEST_CASE("The goal that has to wait says more than the one that does not", "[gardner.stuck]")
{
    REQUIRE(SaysMore(Cause::Talk, false, Cause::Idle, true));
    REQUIRE_FALSE(SaysMore(Cause::Idle, true, Cause::Talk, false));
    REQUIRE(SaysMore(Cause::Talk, true, Cause::Talk, false));
    REQUIRE_FALSE(SaysMore(Cause::Talk, false, Cause::Talk, false));
    REQUIRE(SaysMore(Cause::Idle, true, Cause::Idle, false));
    REQUIRE_FALSE(SaysMore(Cause::Idle, false, Cause::Idle, true));
    REQUIRE(SaysMore(Cause::Idle, false, Cause::Over, false));
    REQUIRE_FALSE(SaysMore(Cause::Over, false, Cause::Idle, false));
    REQUIRE(SaysMore(Cause::Over, true, Cause::Idle, false));
}

TEST_CASE("Lines of one quest that speak for another", "[gardner.stuck]")
{
    using enum Gardner::Story::Fact;
    using enum Gardner::Story::Relation;
    const auto belongs = [](Gardner::Story::Fact aFact, uint16_t aStage, int16_t aValue, Gardner::Story::Relation aIs, uint32_t aQuest = kBlade) { return Belongs({kBlade, aStage, aValue, aFact, aIs, false}, aQuest); };
    REQUIRE(belongs(Done, 10, 1, Equal));
    REQUIRE(belongs(Done, 10, 0, Not));
    REQUIRE_FALSE(belongs(Done, 10, 0, Equal));
    REQUIRE_FALSE(belongs(Done, 10, 1, Not));
    REQUIRE_FALSE(belongs(Done, 10, 1, Equal, kReport));
    REQUIRE(belongs(Running, 0, 1, Equal));
    REQUIRE_FALSE(belongs(Running, 0, 0, Equal));
    REQUIRE_FALSE(belongs(Completed, 0, 0, Equal));
    REQUIRE(belongs(Stage, 0, 20, Equal));
    REQUIRE(belongs(Stage, 0, 15, Below));
    REQUIRE(belongs(Stage, 0, 15, AtLeast));
    REQUIRE_FALSE(belongs(Stage, 0, 200, Not));
    REQUIRE_FALSE(belongs(Stage, 0, 0, Equal));
    REQUIRE_FALSE(belongs(Carries, 0, 1, Equal));
}

TEST_CASE("The lists of people fit the rules", "[gardner.stuck]")
{
    REQUIRE(std::is_sorted(std::begin(Tables::Leads), std::end(Tables::Leads), [](const Lead& acLeft, const Lead& acRight) { return acLeft.Quest < acRight.Quest; }));
    REQUIRE(std::is_sorted(std::begin(Tables::Talks), std::end(Tables::Talks), [](const Talk& acLeft, const Talk& acRight) { return acLeft.Quest < acRight.Quest; }));
    REQUIRE(std::is_sorted(std::begin(Tables::Known), std::end(Tables::Known)));
    for (const Lead& lead : Tables::Leads)
        REQUIRE(lead.First + lead.Count <= std::size(Tables::Checks));
    for (const Talk& talk : Tables::Talks)
    {
        REQUIRE(talk.First + talk.Count <= std::size(Tables::Checks));
        // A talk that does not say whose it is would hide everybody's.
        const auto checks = std::span(Tables::Checks).subspan(talk.First, talk.Count);
        REQUIRE(std::any_of(checks.begin(), checks.end(), [](const auto& acCheck) { return Gardner::Story::Names(acCheck); }));
    }
    for (const Ended& ended : Tables::Over)
        REQUIRE(ended.First + ended.Count <= std::size(Tables::Checks));
    // The report comes first and is no refusal.
    REQUIRE(std::any_of(std::begin(Tables::Talks), std::end(Tables::Talks), [](const Talk& acTalk)
    {
        const auto checks = std::span(Tables::Checks).subspan(acTalk.First, acTalk.Count);
        return acTalk.Quest == kReport && !acTalk.Refusal && std::any_of(checks.begin(), checks.end(), [](const auto& acCheck) { return acCheck.About == kReport && acCheck.Stage == 230 && acCheck.Asks == Gardner::Story::Fact::Done; });
    }));
    // A goal of A Blade in the Dark leads to Delphine, and Diplomatic Immunity has a talk that hides it.
    REQUIRE(std::any_of(std::begin(Tables::Leads), std::end(Tables::Leads), [](const Lead& acLead) { return acLead.Quest == kBlade && acLead.Goal == 10 && acLead.Role == 44; }));
    REQUIRE(std::any_of(std::begin(Tables::Talks), std::end(Tables::Talks), [](const Talk& acTalk) { return acTalk.Quest == kReport; }));
}

TEST_CASE("A door that another quest should have opened", "[gardner.stuck]")
{
    // The hidden room in Riverwood. How many of the rules want it open for a save that has come this far
    const auto open = [](std::map<uint32_t, std::set<uint16_t>> aDone)
    {
        size_t rows{};
        for (const auto& door : Gardner::Gates::Doors)
            rows += Gardner::Story::Holds(std::span(Gardner::Gates::Checks).subspan(door.First, door.Count), [&](const Gardner::Story::Check& acCheck)
            {
                REQUIRE(acCheck.Asks == Gardner::Story::Fact::Done);
                return static_cast<int32_t>(aDone[acCheck.About].contains(acCheck.Stage));
            });
        return rows;
    };
    REQUIRE(open({}) == 0);
    REQUIRE(open({{kReport, {200}}}) == 0);
    REQUIRE(open({{kReport, {200, 230}}}) == 1);
    REQUIRE(open({{kReport, {230, 240}}}) == 0);
    REQUIRE(open({{kReport, {230, 250}}}) == 0); // The report was left out, so nobody waits.
    REQUIRE(open({{kReport, {230, 255}}}) == 0);
    REQUIRE(open({{kReport, {230, 250}}, {kWall, {10}}}) == 0);
    REQUIRE(open({{kReport, {230, 250}}, {kWall, {10, 30}}}) == 1);
    REQUIRE(open({{kReport, {230, 240, 250}}, {kWall, {30, 50, 60}}}) == 0);
}
