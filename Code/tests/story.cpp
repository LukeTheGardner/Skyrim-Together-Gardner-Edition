#include <Gardner/GeneratedStory.h>
#include <catch2/catch.hpp>
#include <algorithm>
#include <map>
#include <set>
#include <vector>

using namespace Gardner::Story;

namespace
{
// One player's own quests, as the client reads them
struct Journal
{
    std::map<uint32_t, std::set<uint16_t>> Quests;
    std::map<uint32_t, int32_t> Bag{}, Globals{};
    uint16_t Role{0xFFFF}; // of the person who speaks
    uint32_t Person{}, Group{};
    std::set<uint16_t> Along{}; // what the companion's talk took as well

    std::vector<uint16_t> Done(uint32_t aQuest) const
    {
        const auto it = Quests.find(aQuest);
        return it == Quests.end() ? std::vector<uint16_t>{} : std::vector<uint16_t>{it->second.begin(), it->second.end()};
    }

    int32_t operator()(const Check& acCheck) const
    {
        const auto it = Quests.find(acCheck.About);
        switch (acCheck.Asks)
        {
        case Fact::Done: return it != Quests.end() && it->second.contains(acCheck.Stage);
        case Fact::Stage: return it == Quests.end() || it->second.empty() ? 0 : *it->second.rbegin();
        case Fact::Running: return it != Quests.end();
        case Fact::Completed: return 0;
        case Fact::Carries: return Bag.contains(acCheck.About) ? Bag.at(acCheck.About) : 0;
        case Fact::Global: return Globals.contains(acCheck.About) ? Globals.at(acCheck.About) : 0;
        case Fact::Speaker: return acCheck.Stage == Role;
        case Fact::Person: return acCheck.About == Person;
        case Fact::Along: return Along.contains(acCheck.Stage);
        case Fact::Among: return acCheck.About == Group;
        }
        return 0;
    }
};

const Step* FindStep(uint32_t aQuest, uint16_t aStage)
{
    for (const Step& step : Of(Tables::Steps, aQuest))
        if (step.Stage == aStage)
            return &step;
    return nullptr;
}

Verdict Offer(const Journal& acGiver, const Journal& acMine, uint32_t aQuest, uint16_t aStage)
{
    const Step* pStep = FindStep(aQuest, aStage);
    REQUIRE(pStep);
    const auto before = acGiver.Done(aQuest), mine = acMine.Done(aQuest);
    const std::vector since{aStage};
    return Judge(aStage, std::span{Tables::Ways}.subspan(pStep->First, pStep->Count), Tables::Checks, {Of(Tables::Marks, aQuest), Of(Tables::Brings, aQuest), Of(Tables::Besides, aQuest)}, {before, since}, mine, acMine);
}

bool Held(const Journal& acMine, uint32_t aQuest, uint16_t aAlias)
{
    for (const Hold& hold : Of(Tables::Holds, aQuest))
        if (hold.Alias == aAlias && Holds(std::span{Tables::Checks}.subspan(hold.First, hold.Count), acMine))
            return true;
    return false;
}

constexpr uint32_t kBleakFalls = 0xD0800, kDragonRising = 0x2610C;
}

TEST_CASE("Checks are joined as the game joins its conditions", "[gardner.story]")
{
    const Journal mine{{{1, {10, 20}}}};
    const Check both[] = {{1, 10, 1, Fact::Done, Relation::Equal, false}, {1, 20, 1, Fact::Done, Relation::Equal, false}};
    const Check open[] = {{1, 10, 1, Fact::Done, Relation::Equal, false}, {1, 30, 1, Fact::Done, Relation::Equal, false}};
    const Check either[] = {{1, 30, 1, Fact::Done, Relation::Equal, true}, {1, 20, 1, Fact::Done, Relation::Equal, false}, {1, 0, 25, Fact::Stage, Relation::Below, false}};
    const Check later[] = {{1, 10, 1, Fact::Done, Relation::Equal, true}, {1, 20, 1, Fact::Done, Relation::Equal, false}, {1, 0, 25, Fact::Stage, Relation::AtLeast, false}};
    const Check last[] = {{1, 30, 1, Fact::Done, Relation::Equal, true}};
    REQUIRE(Holds({}, mine));
    REQUIRE(Holds(both, mine));
    REQUIRE_FALSE(Holds(open, mine));
    REQUIRE(Holds(either, mine));
    REQUIRE_FALSE(Holds(later, mine));
    REQUIRE_FALSE(Holds(last, mine));

    REQUIRE((Compare(1, Relation::Equal, 1) && !Compare(1, Relation::Equal, 2)));
    REQUIRE((Compare(1, Relation::Not, 2) && !Compare(1, Relation::Not, 1)));
    REQUIRE((Compare(2, Relation::Above, 1) && !Compare(1, Relation::Above, 1)));
    REQUIRE((Compare(1, Relation::AtLeast, 1) && !Compare(0, Relation::AtLeast, 1)));
    REQUIRE((Compare(0, Relation::Below, 1) && !Compare(1, Relation::Below, 1)));
    REQUIRE((Compare(1, Relation::AtMost, 1) && !Compare(2, Relation::AtMost, 1)));
}

TEST_CASE("A step counts for a companion at the same point and for nobody else", "[gardner.story]")
{
    const Check checks[] = {{1, 20, 1, Fact::Done, Relation::Equal, false}, {1, 30, 0, Fact::Done, Relation::Equal, false}};
    const Way exact[] = {{0, 2, 20}}, partial[] = {{0, 2, 0}}, open[] = {{0, 0, 0}};
    // Stage 15 only remembers a question. The players answered differently at 25 and 26.
    const Mark marks[] = {{1, 10, false}, {1, 20, false}, {1, 22, false}, {1, 25, true}, {1, 26, true}, {1, 30, false}, {1, 40, false}};
    const std::vector<uint16_t> theirs{10, 15, 20, 22, 25};
    std::vector<uint16_t> since{30};
    const auto judge = [&](std::span<const Way> acWays, std::vector<uint16_t> aMine)
    {
        const Journal mine{{{1, {aMine.begin(), aMine.end()}}}};
        return Judge(30, acWays, checks, {marks, {}, {}}, {theirs, since}, aMine, mine);
    };

    REQUIRE(judge(exact, {10, 20, 22, 26}) == Verdict::Take);
    REQUIRE(judge(partial, {10, 20, 22, 26}) == Verdict::Take);
    REQUIRE(judge(open, {10, 20, 22, 26}) == Verdict::Take);
    // Stage 10 is missing. Only a line whose conditions say everything can tell that this doesn't matter.
    REQUIRE(judge(exact, {20, 22}) == Verdict::Take);
    REQUIRE(judge(partial, {20, 22}) == Verdict::Wait);
    REQUIRE(judge(open, {20, 22}) == Verdict::Wait);
    // Nobody jumps over 22, which the companion has done on the way from 20 to 30.
    REQUIRE(judge(exact, {10, 20}) == Verdict::Wait);
    REQUIRE(judge(partial, {10, 20}) == Verdict::Wait);
    REQUIRE(judge(exact, {10}) == Verdict::Wait);
    REQUIRE(judge(exact, {}) == Verdict::Wait);
    REQUIRE(judge(exact, {10, 20, 22, 30}) == Verdict::Never);
    REQUIRE(judge(exact, {10, 20, 22, 40}) == Verdict::Never);
    REQUIRE(judge(open, {10, 20, 22, 40}) == Verdict::Never);
    // The code of stage 30 also completed 40 in the companion's game, and did the same here a moment earlier.
    since = {30, 40};
    REQUIRE(judge(exact, {10, 20, 22, 40}) == Verdict::Take);
    REQUIRE(judge(open, {10, 20, 22}) == Verdict::Take);
    REQUIRE(judge(open, {10, 20}) == Verdict::Wait);
}

TEST_CASE("Nobody jumps over a stage that a companion has done on the way", "[gardner.story]")
{
    // The line only asks for stage 20 or later. Clavicus Vile appears at 50, and 60 is about him. 70 is another errand.
    const Check checks[] = {{1, 0, 20, Fact::Stage, Relation::AtLeast, false}};
    const Way ways[] = {{0, 1, 20}};
    const Mark marks[] = {{1, 10, false}, {1, 20, false}, {1, 30, true}, {1, 50, false}, {1, 60, false}, {1, 70, false}};
    std::vector<Bring> brings;
    const auto judge = [&](std::vector<uint16_t> aBefore, std::vector<uint16_t> aSince, std::vector<uint16_t> aMine)
    {
        const Journal mine{{{1, {aMine.begin(), aMine.end()}}}};
        return Judge(60, ways, checks, {marks, brings, {}}, {aBefore, aSince}, aMine, mine);
    };
    REQUIRE(judge({10, 20, 50}, {60}, {10, 20, 50}) == Verdict::Take);
    REQUIRE(judge({10, 20, 50}, {60}, {10, 20}) == Verdict::Wait);
    REQUIRE(judge({10, 20}, {50, 60}, {10, 20}) == Verdict::Wait); // both at once
    // What lies behind the line, a different answer and an errand on the side are no jump. Neither is what nobody has done.
    REQUIRE(judge({10, 20, 50}, {60}, {20, 50}) == Verdict::Take);
    REQUIRE(judge({10, 20, 30, 50}, {60}, {10, 20, 50}) == Verdict::Take);
    REQUIRE(judge({10, 20, 50, 70}, {60}, {10, 20, 50}) == Verdict::Take);
    REQUIRE(judge({10, 20}, {60}, {10, 20}) == Verdict::Take);
    // The code of 60 completes 50 itself, so it comes with it. That says nothing about another stage or another step.
    brings = {{1, 60, 50}};
    REQUIRE(judge({10, 20, 50}, {60}, {10, 20}) == Verdict::Take);
    REQUIRE(judge({10, 20}, {50, 60}, {10, 20}) == Verdict::Take);
    for (const Bring& other : {Bring{1, 60, 20}, Bring{1, 70, 50}})
    {
        brings = {other};
        REQUIRE(judge({10, 20, 50}, {60}, {10, 20}) == Verdict::Wait);
    }
}

TEST_CASE("What a quest needs in any order is no sign that somebody went on without the rest", "[gardner.story]")
{
    // Somebody wants the things of 30, 40 and 50. 35 leads to 40. 60 comes when all are there.
    const Check checks[] = {{1, 20, 1, Fact::Done, Relation::Equal, false}};
    const Way exact[] = {{0, 1, 20}}, partial[] = {{0, 1, 0}};
    const Mark marks[] = {{1, 20, false}, {1, 30, false}, {1, 35, false}, {1, 40, false}, {1, 50, false}, {1, 60, false}};
    const Beside all[] = {{1, 30, 35}, {1, 30, 40}, {1, 30, 50}, {1, 40, 30}, {1, 40, 50}, {1, 50, 30}, {1, 50, 35}, {1, 50, 40}, {1, 60, 20}};
    const auto judge = [&](uint16_t aStage, std::span<const Way> acWays, std::span<const Beside> acBesides, std::vector<uint16_t> aBefore, std::vector<uint16_t> aMine)
    {
        const Journal mine{{{1, {aMine.begin(), aMine.end()}}}};
        const std::vector since{aStage};
        return Judge(aStage, acWays, checks, {marks, {}, acBesides}, {aBefore, since}, aMine, mine);
    };
    // This player has brought another thing first, or is on the way to it.
    for (const std::vector<uint16_t>& mine : {std::vector<uint16_t>{20, 50}, {20, 35}, {20, 35, 40, 50}})
    {
        REQUIRE(judge(30, exact, all, {20}, mine) == Verdict::Take);
        REQUIRE(judge(30, exact, {}, {20}, mine) == Verdict::Never);
    }
    // The companion has, and this player still lacks it.
    REQUIRE(judge(50, exact, all, {20, 30, 35, 40}, {20}) == Verdict::Take);
    REQUIRE(judge(50, partial, all, {20, 30, 35, 40}, {20}) == Verdict::Take);
    REQUIRE(judge(50, exact, {}, {20, 30, 35, 40}, {20}) == Verdict::Wait);
    // That says nothing about what else there is: where all of it comes together, and what leads to this very thing.
    REQUIRE(judge(30, exact, all, {20}, {20, 50, 60}) == Verdict::Never);
    REQUIRE(judge(40, exact, all, {20, 30, 35}, {20}) == Verdict::Wait);
    REQUIRE(judge(40, exact, all, {20, 30, 35}, {20, 35}) == Verdict::Take);
    REQUIRE(judge(30, exact, all, {20}, {20, 30, 50}) == Verdict::Never);
}

TEST_CASE("Ingun, Madesi, Haelga's friends and Delvin take their things in any order", "[gardner.story]")
{
    constexpr uint32_t kIngun = 0x53308, kMadesi = 0x5B3A5, kHaelga = 0x41F91, kDelvin = 0x4C6C2, kIsran = 0x2004E24, kGuild = 0x84ABD, kVale = 0x2002853;
    struct { uint32_t Quest; std::vector<std::set<uint16_t>> Parts; } const quests[] = {
        {kIngun, {{30}, {40}, {50}}}, {kMadesi, {{30}, {40}, {50}}}, {kHaelga, {{30}, {40}, {50}}},
        {kDelvin, {{20, 25}, {30, 35}, {40, 45}, {50, 55}, {60, 65}, {70, 75}, {80, 85}}}, {kIsran, {{40}, {45, 50}}},
        {kGuild, {{20}, {30}, {40}}}, {kVale, {{60, 65, 70}, {80, 81, 82}, {85, 86, 87}, {90, 91, 92}, {95, 96, 97}}}};
    size_t pairs = 0;
    for (const auto& [quest, parts] : quests)
        for (const auto& one : parts)
            for (const auto& two : parts)
                for (const uint16_t stage : one)
                    for (const uint16_t other : two)
                    {
                        const bool beside = IsBeside(Of(Tables::Besides, quest), stage, other);
                        REQUIRE(beside == (&one != &two && FindStep(quest, stage)));
                        pairs += beside;
                    }
    REQUIRE(pairs == std::size(Tables::Besides)); // and no other quest does

    // Somebody has sold the last thing on the list first. The companion now sells another one.
    for (const uint16_t stage : std::initializer_list<uint16_t>{30, 40})
        for (const uint32_t quest : {kIngun, kMadesi})
        {
            const Step* pStep = FindStep(quest, stage);
            REQUIRE((pStep && pStep->Asks));
            const auto checks = std::span{Tables::Checks}.subspan(Tables::Ways[pStep->First].First, Tables::Ways[pStep->First].Count);
            Journal giver{{{quest, {10, 20}}}}, mine{{{quest, {10, 20, 50}}}};
            REQUIRE(Offer(giver, mine, quest, stage) == Verdict::Wait); // without the things
            for (const Check& check : checks)
                if (check.Asks == Fact::Carries)
                    mine.Bag[check.About] = check.Value;
                else if (check.Asks == Fact::Person)
                    mine.Person = check.About;
            REQUIRE(Offer(giver, mine, quest, stage) == Verdict::Take);
            mine.Quests[quest].insert(60);
            REQUIRE(Offer(giver, mine, quest, stage) == Verdict::Never);
        }
}

TEST_CASE("A line that is content with one of several stages asks nobody for another one", "[gardner.story]")
{
    // 15 is the thing found too early, 40 the one found when it was asked for at 20. Both end at 60. 30 is something else on the way.
    const Mark marks[] = {{1, 15, false}, {1, 20, false}, {1, 30, false}, {1, 40, false}};
    const auto judge = [&](std::vector<Check> aChecks, std::vector<uint16_t> aBefore, std::vector<uint16_t> aMine)
    {
        const Way ways[] = {{0, uint16_t(aChecks.size()), 0}};
        const Journal mine{{{1, {aMine.begin(), aMine.end()}}}};
        const std::vector<uint16_t> since{60};
        return Judge(60, ways, aChecks, {marks, {}, {}}, {aBefore, since}, aMine, mine);
    };
    const Check early{1, 15, 1, Fact::Done, Relation::Equal, false}, found{1, 40, 1, Fact::Done, Relation::Equal, false};
    const auto either = [](Check aCheck) { aCheck.Or = true; return aCheck; };
    const Check now40{1, 0, 40, Fact::Stage, Relation::Equal, true}, alone{1, 20, 1, Fact::Done, Relation::Equal, false};
    for (const std::vector<Check>& line : {std::vector{now40, early}, {either(early), found}, {alone, now40, early}, {now40, early, alone}, {{1, 50, 0, Fact::Done, Relation::Equal, false}, now40, early}, {either(early), {1, 40, 0, Fact::Done, Relation::Not, false}}})
    {
        REQUIRE(judge(line, {15, 20, 40}, {20, 40}) == Verdict::Take);
        REQUIRE(judge(line, {20, 40}, {15, 20}) == Verdict::Take);
        REQUIRE(judge(line, {20, 40}, {20}) == Verdict::Wait); // still searching
        REQUIRE(judge(line, {15, 20, 30, 40}, {20, 40}) == Verdict::Wait); // 30 is missing, and no line says that this is fine.
    }
    // Whoever has none of them is behind, whatever else the line asks for.
    const std::vector<uint16_t> theirs{15, 20, 40}, since{60}, searching{20}, late{20, 40};
    const Check line[] = {now40, early};
    REQUIRE(Lacks(60, 0, line, {marks, {}, {}}, {theirs, since}, searching));
    REQUIRE_FALSE(Lacks(60, 0, line, {marks, {}, {}}, {theirs, since}, late));
    REQUIRE(Lacks(60, 0, {}, {marks, {}, {}}, {theirs, since}, late));
    // One that asks for the stage alone, that is also content without it, or that is about something else says nothing.
    REQUIRE(judge({now40, {1, 15, 0, Fact::Done, Relation::Equal, false}}, {15, 20, 40}, {20, 40}) == Verdict::Wait);
    REQUIRE(judge({now40, {1, 0, 15, Fact::Stage, Relation::AtLeast, false}}, {15, 20, 40}, {20, 40}) == Verdict::Wait);
    REQUIRE(judge({now40, {2, 15, 1, Fact::Done, Relation::Equal, false}}, {15, 20, 40}, {20, 40}) == Verdict::Wait);
    REQUIRE(judge({found}, {15, 20, 40}, {20, 40}) == Verdict::Wait);
    REQUIRE(judge({now40, {1, 40, 1, Fact::Done, Relation::Equal, false}}, {15, 20, 40}, {20, 40}) == Verdict::Wait);
}

TEST_CASE("Two bards bring an instrument back, whoever found it before they were sent", "[gardner.story]")
{
    constexpr uint32_t kFlute = 0xD9431, kLute = 0xD93FA, kDrum = 0xD944F, kLaidToRest = 0x25F3E, kHeart = 0x25231;
    const auto hands = [](uint32_t aQuest, uint16_t aStage, std::set<uint16_t> aTheirs, std::set<uint16_t> aMine)
    {
        Journal mine{{{aQuest, aMine}}};
        const Step* pStep = FindStep(aQuest, aStage);
        REQUIRE(pStep);
        const Way& way = Tables::Ways[pStep->First + pStep->Count - 1];
        for (const Check& check : std::span{Tables::Checks}.subspan(way.First, way.Count))
            if (check.Asks == Fact::Speaker)
                mine.Role = check.Stage;
            else if (check.Asks == Fact::Person)
                mine.Person = check.About;
        // The client only looks at stages that the tables name.
        const auto seen = [&](const std::set<uint16_t>& acStages)
        {
            std::vector<uint16_t> result;
            for (const uint16_t stage : acStages)
                if (FindStep(aQuest, stage) || std::ranges::any_of(Of(Tables::Marks, aQuest), [&](const Mark& acMark) { return acMark.Stage == stage; }))
                    result.push_back(stage);
            return result;
        };
        const std::vector<uint16_t> before = seen(aTheirs), since{aStage}, done = seen(aMine);
        const auto read = [&](const Check& acCheck) { return acCheck.Asks == Fact::Member || acCheck.Asks == Fact::Completed ? 1 : mine(acCheck); };
        return Judge(aStage, std::span{Tables::Ways}.subspan(pStep->First, pStep->Count), Tables::Checks,
                     {Of(Tables::Marks, aQuest), Of(Tables::Brings, aQuest), Of(Tables::Besides, aQuest)}, {before, since}, done, read);
    };
    for (const uint32_t quest : {kFlute, kLute, kDrum})
    {
        const std::set<uint16_t> early = quest == kFlute ? std::set<uint16_t>{0, 15, 20, 40} : std::set<uint16_t>{0, 15, 20}, later{0, 20, 40};
        for (const auto& theirs : {early, later})
        {
            for (const auto& mine : {early, later})
                REQUIRE(hands(quest, 200, theirs, mine) == Verdict::Take);
            REQUIRE(hands(quest, 200, theirs, {0, 20}) == Verdict::Wait); // still searching
            REQUIRE(hands(quest, 200, theirs, {0}) == Verdict::Wait);
        }
        // Whoever has it already can still bring the job to somebody who has never seen it.
        REQUIRE(hands(quest, 20, {0, 15}, {0}) == Verdict::Take);
        REQUIRE(hands(quest, 20, {0}, {0, 15}) == Verdict::Take);
    }
    // Only one of them has talked to the ghost before the jarl hears of it, and only one of them struck the last blow.
    REQUIRE(hands(kLaidToRest, 200, {1, 5, 10, 20, 25, 30, 40, 50, 60, 70, 95, 100, 120, 130}, {1, 5, 10, 20, 25, 30, 40, 50, 60, 70, 95, 100, 120}) == Verdict::Take);
    REQUIRE(hands(kLaidToRest, 200, {1, 5, 10, 20, 25, 30, 40, 50, 60, 70, 95, 100, 120}, {1, 5, 10, 20, 25, 30, 40, 50, 60, 70, 95, 100}) == Verdict::Wait);
    REQUIRE(hands(kHeart, 100, {0, 1, 10, 30, 40}, {0, 1, 10, 40}) == Verdict::Take);
    REQUIRE(hands(kHeart, 100, {0, 1, 10, 40}, {0, 1, 10, 30}) == Verdict::Take);
    REQUIRE(hands(kHeart, 100, {0, 1, 10, 30, 40}, {0, 1, 10}) == Verdict::Wait);
    // Ralis gives his news to whoever has found the hall. That one of them has looked into one more corner of it is nothing to him.
    constexpr uint32_t kUnearthed = 0x401810B;
    const std::set<uint16_t> hall{11, 14, 40, 100, 101, 110, 130, 200, 230, 240, 242};
    auto corner = hall;
    corner.insert(241);
    for (const auto& theirs : {hall, corner})
        for (const auto& mine : {hall, corner})
            REQUIRE(hands(kUnearthed, 210, theirs, mine) == Verdict::Take);
    // He takes on anybody, with or without the rumor from the inn.
    for (const std::set<uint16_t>& theirs : {std::set<uint16_t>{}, std::set<uint16_t>{10}})
        for (const std::set<uint16_t>& mine : {std::set<uint16_t>{}, std::set<uint16_t>{10}})
            REQUIRE(hands(kUnearthed, 11, theirs, mine) == Verdict::Take);
}

TEST_CASE("Some first talks and shrines go in any order", "[gardner.story]")
{
    constexpr uint32_t kGuild = 0x84ABD, kVale = 0x2002853;
    const auto judge = [](uint32_t aQuest, uint16_t aStage, std::vector<uint16_t> aTheirs, std::vector<uint16_t> aMine)
    {
        const Step* pStep = FindStep(aQuest, aStage);
        REQUIRE(pStep);
        return Judge(aStage, std::span{Tables::Ways}.subspan(pStep->First, pStep->Count), Tables::Checks,
                     {Of(Tables::Marks, aQuest), Of(Tables::Brings, aQuest), Of(Tables::Besides, aQuest)}, {aTheirs, {{aStage}}}, aMine, [](const Check& acCheck) { return acCheck.Value; });
    };
    // Three members of the guild have something to say to a new one.
    const std::vector<uint16_t> talks{20, 30, 40};
    for (const uint16_t one : talks)
        for (const uint16_t two : talks)
            if (one != two)
            {
                REQUIRE(judge(kGuild, one, {0, 10}, {0, 10, two}) == Verdict::Take);
                REQUIRE(judge(kGuild, one, {0, 10, two}, {0, 10}) == Verdict::Take);
            }
    REQUIRE(judge(kGuild, 20, {0, 10}, {0, 10, 200}) == Verdict::Never);
    // Somebody has filled the ewer at another shrine first.
    const std::vector<uint16_t> way{0, 10, 30, 36, 50, 55};
    const auto also = [&](std::initializer_list<uint16_t> aStages) { auto result = way; result.insert(result.end(), aStages); return result; };
    REQUIRE(judge(kVale, 80, way, also({85, 86, 87})) == Verdict::Take);
    REQUIRE(judge(kVale, 95, also({60, 65, 70, 80, 81, 82}), also({60, 65, 70})) == Verdict::Take);
    REQUIRE(judge(kVale, 95, also({60, 65, 70}), also({60, 65, 70, 80, 81, 82, 85, 86, 87, 90, 91, 92, 95, 96, 97, 100})) == Verdict::Never);
    REQUIRE(judge(kVale, 80, way, {0, 10, 30}) == Verdict::Wait);
}

TEST_CASE("The prisoner in the embassy goes on talking once he is free", "[gardner.story]")
{
    constexpr uint32_t kDiplomaticImmunity = 0x35D5F;
    const Step* pStep = FindStep(kDiplomaticImmunity, 210);
    REQUIRE((pStep && !pStep->Asks && FindStep(kDiplomaticImmunity, 205)->Asks));
    for (const Way& way : std::span{Tables::Ways}.subspan(pStep->First, pStep->Count))
        for (const bool free : {true, false})
        {
            const auto read = [&](const Check& acCheck) { return acCheck.Asks == Fact::Done && acCheck.Stage == 205 ? free : acCheck.Value; };
            REQUIRE(Holds(std::span{Tables::Checks}.subspan(way.First, way.Count), read) == free);
        }
}

TEST_CASE("What nobody can say before a quest is accepted does not accept it", "[gardner.story]")
{
    // A dig on Solstheim: Ralis explains it at 15 and is paid at 75, both after the goal of 40.
    constexpr uint32_t kUnearthed = 0x401810B;
    for (const int stage : {11, 14, 40})
        REQUIRE(FindStep(kUnearthed, static_cast<uint16_t>(stage))->Accepts);
    REQUIRE((!FindStep(kUnearthed, 15)->Accepts && FindStep(kUnearthed, 75)->Asks));
    // Durak hands out crossbows at the fort, and by then everybody there is on the way to Isran.
    constexpr uint32_t kDawnguard = 0x200D90E;
    REQUIRE((FindStep(kDawnguard, 20)->Accepts && !FindStep(kDawnguard, 15)->Accepts));
}

TEST_CASE("Whoever missed the farewell in Riverwood still goes on at Dragonsreach", "[gardner.story]")
{
    constexpr uint32_t kBeforeTheStorm = 0x4E50D;
    // The code of 100 and 110 completes 30 and 50 itself, through the quest of whoever came along from Helgen.
    for (const int stage : {100, 110})
        for (const int lower : {30, 50})
        {
            const auto brings = Of(Tables::Brings, kBeforeTheStorm);
            REQUIRE(std::any_of(brings.begin(), brings.end(), [&](const Bring& acBring) { return acBring.Stage == stage && acBring.Other == lower; }));
        }
    // The talk with the jarl, asked by somebody who has only listened so far
    const std::vector<uint16_t> theirs{0, 1, 5, 10, 14, 15, 30, 50, 75, 80, 100}, since{110}, mine{0, 1, 5, 10, 14, 15, 75, 80, 100};
    const Step* pStep = FindStep(kBeforeTheStorm, 110);
    REQUIRE(pStep);
    const auto ways = std::span{Tables::Ways}.subspan(pStep->First, pStep->Count);
    REQUIRE(std::any_of(ways.begin(), ways.end(), [&](const Way& acWay)
    { return !Lacks(110, acWay.From, {}, {Of(Tables::Marks, kBeforeTheStorm), Of(Tables::Brings, kBeforeTheStorm), {}}, {theirs, since}, mine); }));
}

TEST_CASE("What a player carries and whose part the speaker has count as well", "[gardner.story]")
{
    // Bring at least three of an item to whoever has role 7 in this player's own quest, once a counter has reached 2.
    const Check checks[] = {{1, 20, 1, Fact::Done, Relation::Equal, false}, {0x5000, 0, 3, Fact::Carries, Relation::AtLeast, false},
                            {1, 7, 1, Fact::Speaker, Relation::Equal, false}, {0x6000, 0, 2, Fact::Global, Relation::AtLeast, false}};
    const Way ways[] = {{0, 4, 20}};
    const std::vector<uint16_t> theirs{10, 20}, since{30}, done{10, 20};
    const auto judge = [&](const Journal& acMine) { return Judge(30, ways, checks, {}, {theirs, since}, done, acMine); };
    const Journal ready{{{1, {10, 20}}}, {{0x5000, 3}}, {{0x6000, 2}}, 7};
    REQUIRE(judge(ready) == Verdict::Take);
    Journal other = ready;
    other.Bag[0x5000] = 2;
    REQUIRE(judge(other) == Verdict::Wait);
    other = ready;
    other.Globals.clear();
    REQUIRE(judge(other) == Verdict::Wait);
    other = ready;
    other.Role = 8;
    REQUIRE(judge(other) == Verdict::Wait);
}

TEST_CASE("Two players in Dragon Rising keep in step while a third goes their own way", "[gardner.story]")
{
    constexpr uint16_t kBalgruuf = 5, kHrongar = 10;
    Journal first{{{kDragonRising, {10, 12, 13, 15, 30, 40, 45, 46, 48, 50, 52, 55, 60, 65, 70, 80, 85, 90}}}};
    first.Role = kBalgruuf;
    Journal second = first;
    REQUIRE(Offer(first, second, kDragonRising, 150) == Verdict::Take);
    // The Greybeards call as soon as the soul is taken. Whoever has not come to that yet stays behind.
    first.Quests[kDragonRising].insert(100);
    REQUIRE(Offer(first, second, kDragonRising, 150) == Verdict::Wait);
    first.Quests[kDragonRising].erase(100);
    // In a save where somebody else is the Jarl, a talk with this one changes nothing.
    second.Role = kHrongar;
    REQUIRE(Offer(first, second, kDragonRising, 150) == Verdict::Wait);
    second.Role = kBalgruuf;
    // The second one arrives before the dragon is dead in their game. Their own fight has to end first.
    second.Quests[kDragonRising].erase(90);
    REQUIRE(Offer(first, second, kDragonRising, 150) == Verdict::Wait);
    // The third never went to the watchtower, or reported to the Jarl long ago.
    const Journal before{{{kDragonRising, {10, 12, 13, 15}}}, {}, {}, kBalgruuf}, after{{{kDragonRising, {10, 40, 80, 90, 150, 160}}}, {}, {}, kBalgruuf};
    REQUIRE(Offer(first, before, kDragonRising, 150) == Verdict::Wait);
    REQUIRE(Offer(first, after, kDragonRising, 150) == Verdict::Never);
    REQUIRE(Offer(first, {}, kDragonRising, 150) == Verdict::Wait);
    // What a player says to volunteer or to ask for more is a different answer beside it.
    REQUIRE_FALSE(FindStep(kDragonRising, 20));
}

TEST_CASE("Whoever brings the Dragonstone back brings it back for both", "[gardner.story]")
{
    constexpr uint32_t kDragonstone = 0xDF202;
    constexpr uint16_t kFarengar = 54;
    // The first one has walked past the study, where Farengar talks with a stranger. That starts a scene and takes 182.
    const Journal first{{{kBleakFalls, {5, 8, 10, 15, 20, 50, 60, 90, 100, 180, 182}}}, {{kDragonstone, 1}}, {}, kFarengar};
    Journal second{{{kBleakFalls, {10, 20, 50, 180}}}, {{kDragonstone, 1}}, {}, kFarengar};
    REQUIRE(Offer(first, second, kBleakFalls, 190) == Verdict::Take);
    // The code of the step ends that scene, so nobody has to hear it out first.
    REQUIRE(FindStep(kBleakFalls, 190)->Cuts);
    second.Role = 4;
    REQUIRE(Offer(first, second, kBleakFalls, 190) == Verdict::Wait);
    second.Role = kFarengar;
    second.Quests[kBleakFalls].erase(180);
    REQUIRE(Offer(first, second, kBleakFalls, 190) == Verdict::Wait);
}

TEST_CASE("The first task of the court wizard fits whoever has the stone already", "[gardner.story]")
{
    constexpr uint32_t kDragonstone = 0xDF202, kFarengar = 0x13BBB;
    const Journal first{{{kBleakFalls, {10, 20}}}};
    Journal second = first;
    second.Person = kFarengar;
    REQUIRE(Offer(first, second, kBleakFalls, 50) == Verdict::Take);
    // With the stone the line would hand it over at once. Nobody would ask this player for it later.
    second.Bag[kDragonstone] = 1;
    REQUIRE(Offer(first, second, kBleakFalls, 50) == Verdict::Wait);
    second.Along = {180};
    REQUIRE(Offer(first, second, kBleakFalls, 50) == Verdict::Take);
}

TEST_CASE("Both take the job in Karthwasten, and each chooses a side", "[gardner.story]")
{
    constexpr uint32_t kMine = 0x622E8, kAinethach = 0x13B69;
    // The first one has seen the quarrel, the second one stood a little further away.
    const Journal first{{{kMine, {5, 7, 10}}}, {}, {}, 2, kAinethach};
    const Journal second{{{kMine, {}}}, {}, {}, 2, kAinethach};
    const Step* pJob = FindStep(kMine, 20);
    REQUIRE((pJob && pJob->Accepts && !pJob->Asks));
    REQUIRE(Offer(first, second, kMine, 20) == Verdict::Take);
    // Nobody else in the village has that job.
    REQUIRE(Offer(first, {{{kMine, {}}}, {}, {}, 2, 0x622E5}, kMine, 20) == Verdict::Wait);
    const Step* pSide = FindStep(kMine, 30);
    REQUIRE((pSide && pSide->Asks));
    // Atar only lets those change sides whom he has told of the mine, also if they work for Ainethach already. Nothing else is like that.
    REQUIRE((FindStep(kMine, 8)->Accepts && FindStep(kMine, 8)->Later));
    REQUIRE(std::ranges::count_if(Tables::Steps, [](const Step& acStep) { return acStep.Later; }) == 1);
    const auto labels = Of(Tables::Labels, kMine);
    REQUIRE(std::any_of(labels.begin(), labels.end(), [](const Label& acLabel) { return acLabel.Stage == 30; }));
}

TEST_CASE("The way in which a player could have said a line decides what they get", "[gardner.story]")
{
    const Check checks[] = {{0x900, 0, 1, Fact::Person, Relation::Equal, false}, {0x901, 0, 1, Fact::Person, Relation::Equal, false}};
    const Way ways[] = {{0, 1, 20, 0, 1}, {1, 1, 20, 1, 1}};
    const std::vector<uint16_t> theirs{20}, since{30}, mine{20};
    for (const uint32_t person : {0x900, 0x901, 0x902})
    {
        const Way* pWay = nullptr;
        const auto verdict = Judge(30, ways, checks, {}, {theirs, since}, mine, Journal{{}, {}, {}, 0, person}, &pWay);
        REQUIRE((verdict == Verdict::Take) == (person != 0x902));
        REQUIRE(pWay == (person == 0x900 ? &ways[0] : person == 0x901 ? &ways[1] : nullptr));
    }
}

TEST_CASE("A quest holds its actors only at the stages that need them", "[gardner.story]")
{
    // Balgruuf waits on his throne until Farengar's scene is over, and again once the Dragonstone is back.
    REQUIRE(Held({{{kBleakFalls, {10}}}}, kBleakFalls, 4));
    REQUIRE_FALSE(Held({{{kBleakFalls, {10, 20, 60}}}}, kBleakFalls, 4));
    REQUIRE(Held({{{kBleakFalls, {10, 20, 60, 180}}}}, kBleakFalls, 4));
    REQUIRE_FALSE(Held({{{kBleakFalls, {10, 20, 60, 180}}, {kDragonRising, {40}}}}, kBleakFalls, 4));

    // The game lets him sit in Farengar's room until the player is at the watchtower. A player who is on the way there needs him for
    // nothing, so he can be the one who sends a companion off. He is needed again for the report after the dragon.
    std::map<uint32_t, std::set<uint16_t>> quests{{kBleakFalls, {10, 20, 50, 60, 180, 190}}, {kDragonRising, {10, 12, 13, 15}}};
    const auto held = [&](const std::initializer_list<uint16_t> aStages)
    {
        quests[kDragonRising].insert(aStages);
        return Held({quests}, kDragonRising, 5) || Held({quests}, kBleakFalls, 4);
    };
    REQUIRE(held({}));
    REQUIRE_FALSE(held({20, 40}));
    REQUIRE_FALSE(held({45, 46, 48}));
    REQUIRE_FALSE(held({50, 60, 80}));
    REQUIRE(held({90}));
    REQUIRE_FALSE(held({150, 160}));
}

TEST_CASE("The same words can send two players to different places", "[gardner.story]")
{
    using Goals = std::vector<uint32_t>;
    REQUIRE_FALSE((LeadsElsewhere(Goals{}, Goals{}) || LeadsElsewhere(Goals{7}, Goals{}) || LeadsElsewhere(Goals{7, 8}, Goals{7, 8})));
    REQUIRE((LeadsElsewhere(Goals{7}, Goals{9}) && LeadsElsewhere(Goals{7, 8}, Goals{7, 9})));
    // Nobody knows everything. What is known has to be the same.
    REQUIRE_FALSE((LeadsElsewhere(Goals{0}, Goals{9}) || LeadsElsewhere(Goals{7, 0}, Goals{7, 9}) || LeadsElsewhere(Goals{0, 8}, Goals{7, 0})));
    REQUIRE((LeadsElsewhere(Goals{0, 8}, Goals{7, 9}) && LeadsElsewhere(Goals{8, 0}, Goals{7, 9})));
    // The guards of one camp, one of them dead
    REQUIRE_FALSE((LeadsElsewhere(Goals{7, 8, 9}, Goals{9, 7, 8}) || LeadsElsewhere(Goals{7, 8, 9}, Goals{8, 9, 0}) || LeadsElsewhere(Goals{8, 9, 0}, Goals{7, 8, 9})));

    // One of them is somebody else, wherever that one stands in the list. The answer is the same from both sides.
    const auto apart = [](Goals aMine, Goals aTheirs)
    {
        std::sort(aTheirs.begin(), aTheirs.end());
        const bool first = LeadsElsewhere(aMine, aTheirs);
        do
        {
            REQUIRE((LeadsElsewhere(aMine, aTheirs) == first && LeadsElsewhere(aTheirs, aMine) == first));
        } while (std::next_permutation(aTheirs.begin(), aTheirs.end()));
        return first;
    };
    REQUIRE((apart({1, 2}, {2, 3}) && apart({1, 2, 3, 4, 5, 6}, {2, 7, 3, 4, 5, 6}) && apart({1, 2, 3}, {4, 5, 6})));
    REQUIRE_FALSE((apart({1, 2, 3, 4, 5, 6}, {6, 5, 4, 3, 2, 1}) || apart({1, 1}, {1, 2}) || apart({1, 1, 2}, {1, 2, 2})));
    // An unknown one can be the one that is missing. A second one can't be.
    REQUIRE_FALSE((LeadsElsewhere(Goals{1, 2, 0}, Goals{2, 0, 3}) || LeadsElsewhere(Goals{1, 2}, Goals{0, 0}) || LeadsElsewhere(Goals{1, 1, 2}, Goals{2, 0, 3})));
    REQUIRE((LeadsElsewhere(Goals{1, 2, 0}, Goals{2, 3, 4}) && LeadsElsewhere(Goals{2, 1, 5}, Goals{0, 2, 7}) && LeadsElsewhere(Goals{4, 1, 2}, Goals{2, 3})));

    // A necklace, a statue and a dagger lie in a chest that every game picks. The thing itself is another one in every game.
    const auto seeks = [](uint32_t aQuest, uint16_t aRole) { const auto roles = Of(Tables::Seeks, aQuest); return std::any_of(roles.begin(), roles.end(), [&](const Seek& acSeek) { return acSeek.Role == aRole; }); };
    constexpr uint32_t kNecklace = 0xD9393;
    REQUIRE((seeks(kNecklace, 20) && seeks(0x753A1, 5) && seeks(0xD0755, 12)));
    // Whoever hands in their own brings nothing to somebody who has not found theirs yet.
    const Journal first{{{kNecklace, {10, 15}}}, {}, {}, 17};
    REQUIRE(Offer(first, {{{kNecklace, {10}}}, {}, {}, 17}, kNecklace, 20) == Verdict::Wait);
    REQUIRE(Offer(first, {{{kNecklace, {10, 15}}}, {}, {}, 17}, kNecklace, 20) == Verdict::Take);
}

TEST_CASE("A necklace found too early still counts beside a friend", "[gardner.story]")
{
    // Whoever brings home a dead man's journal has often found the necklace there too. The words that hand the necklace over ask for
    // an open journal, and the game itself only takes the step when the necklace comes into the bag after that.
    constexpr uint32_t kJournal = 0xD9B63, kReyda = 0xD9B64, kPiece = 0x663DA, kWilhelm = 0x136BB;
    const auto said = [&](Journal aMine, std::set<uint16_t> aTheirs = {10, 20, 30})
    {
        aMine.Person = kWilhelm;
        return Offer({{{kReyda, aTheirs}}}, aMine, kReyda, 40);
    };
    Journal early{{{kJournal, {10, 20, 30, 200}}, {kReyda, {10, 20, 30}}}, {{kPiece, 1}}};
    REQUIRE(said(early) == Verdict::Take);
    early.Quests.erase(kJournal);
    REQUIRE(said(early) == Verdict::Take);
    REQUIRE(said({early.Quests}) == Verdict::Wait);
    // The partner's line doesn't ask whether anybody has told them to look for it. Whoever was told is ahead of whoever was not.
    early.Quests[kReyda] = {10, 20};
    REQUIRE(said(early) == Verdict::Wait);
    REQUIRE(said(early, {10, 20}) == Verdict::Take);
    // Whoever has not taken on the job gets nothing.
    early.Quests[kReyda] = {10};
    REQUIRE(said(early, {10, 20}) == Verdict::Wait);
    REQUIRE(said(early, {10}) == Verdict::Wait);
    // The usual words work as before.
    early.Quests[kReyda] = {10, 20, 30};
    early.Quests[kJournal] = {10, 20};
    REQUIRE(said(early) == Verdict::Take);
    early.Quests[kReyda] = {10, 20, 30, 40, 200};
    REQUIRE(said(early) == Verdict::Never);
}

TEST_CASE("The generated tables are sorted and stay inside their lists", "[gardner.story]")
{
    const auto order = [](const auto& acA, const auto& acB) { return acA.Quest < acB.Quest; };
    REQUIRE(std::is_sorted(std::begin(Tables::Holds), std::end(Tables::Holds), order));
    REQUIRE(std::is_sorted(std::begin(Tables::Steps), std::end(Tables::Steps), order));
    REQUIRE(std::is_sorted(std::begin(Tables::Marks), std::end(Tables::Marks), order));
    REQUIRE(std::is_sorted(std::begin(Tables::Labels), std::end(Tables::Labels), order));
    REQUIRE(std::is_sorted(std::begin(Tables::Seeks), std::end(Tables::Seeks), order));
    REQUIRE(std::is_sorted(std::begin(Tables::Brings), std::end(Tables::Brings), order));
    for (const Bring& bring : Tables::Brings)
    {
        // Only a step that asks holds others back that come after it, and never one that holds it back as well.
        const Step* pStep = FindStep(bring.Quest, bring.Stage);
        REQUIRE((pStep && bring.Other != bring.Stage && (bring.Other < bring.Stage || (pStep->Asks && FindStep(bring.Quest, bring.Other)))));
        REQUIRE_FALSE(ComesWith(Of(Tables::Brings, bring.Quest), bring.Other, bring.Stage));
    }
    REQUIRE(std::is_sorted(std::begin(Tables::Besides), std::end(Tables::Besides), order));
    for (const Beside& beside : Tables::Besides)
        REQUIRE((FindStep(beside.Quest, beside.Stage) && beside.Other != beside.Stage));
    bool inside = true;
    for (const Hold& hold : Tables::Holds)
        inside &= size_t(hold.First) + hold.Count <= std::size(Tables::Checks);
    for (const Way& way : Tables::Ways)
        inside &= size_t(way.First) + way.Count <= std::size(Tables::Checks) && size_t(way.Gain) + way.Gains <= std::size(Tables::Gains);
    for (const Greeting& greeting : Tables::Greetings)
        inside &= greeting.Count && size_t(greeting.First) + greeting.Count <= std::size(Tables::Checks);
    for (const Step& step : Tables::Steps)
        inside &= step.Count && size_t(step.First) + step.Count <= std::size(Tables::Ways);
    REQUIRE(inside);
    // Nobody gets nothing, pays nothing or is asked about something without a name.
    for (const Gain& gain : Tables::Gains)
    {
        INFO(std::hex << gain.About << " role " << gain.Role);
        REQUIRE((gain.What == Gives::Friend ? gain.Number >= 1 && gain.Number <= 3 : gain.About != 0));
        REQUIRE((gain.What > Gives::Price || gain.Number > 0));
    }
    // Two talks can follow each other so closely that only the words tell whose they were.
    for (const Step& step : Tables::Steps)
        for (const Way& way : std::span{Tables::Ways}.subspan(step.First, step.Count))
        {
            INFO(std::hex << step.Quest << std::dec << " stage " << step.Stage);
            const auto checks = std::span{Tables::Checks}.subspan(way.First, way.Count);
            REQUIRE(std::any_of(checks.begin(), checks.end(), Names));
        }
    for (const Label& label : Tables::Labels)
    {
        const Step* pStep = FindStep(label.Quest, label.Stage);
        REQUIRE((pStep && pStep->Asks && *label.Text));
    }
    REQUIRE(Of(Tables::Holds, 0x14).empty());
}

TEST_CASE("No words lead past the box in the hall of the Greybeards", "[gardner.story]")
{
    // Arngeir's lesson can be said from 25 on. Whoever has not crossed the hall themselves has no lesson yet, whatever a friend tells.
    constexpr uint32_t kWay = 0x242BA;
    const auto steps = Of(Tables::Steps, kWay);
    const auto step = std::find_if(steps.begin(), steps.end(), [](const Step& acStep) { return acStep.Stage == 30; });
    REQUIRE(step != steps.end());
    const auto ways = std::span{Tables::Ways}.subspan(step->First, step->Count);
    REQUIRE(std::any_of(ways.begin(), ways.end(), [](const Way& acWay) { return acWay.From >= 20; }));
    const auto marks = Of(Tables::Marks, kWay);
    const Known known{marks, Of(Tables::Brings, kWay), Of(Tables::Besides, kWay)};
    const std::vector<uint16_t> late{5, 8}, inside{5, 8, 20, 25}, before{5, 8, 20, 25}, less{5, 8}, since{30}, all{20, 25, 30};
    for (const Way& way : ways)
    {
        REQUIRE(Lacks(30, way.From, {}, known, {before, since}, late));
        REQUIRE(Lacks(30, way.From, {}, known, {less, all}, late)); // The friend has crossed it since their last word.
        REQUIRE_FALSE(Lacks(30, way.From, {}, known, {before, since}, inside));
    }
    // It is a gate for the steps behind it only.
    REQUIRE_FALSE(Lacks(8, 5, {}, known, {before, since}, less));
}
