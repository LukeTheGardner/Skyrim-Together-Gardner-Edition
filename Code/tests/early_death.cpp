#include <catch2/catch.hpp>

#include <Gardner/GeneratedDeaths.h>
#include <Gardner/GeneratedWanted.h>

#include <algorithm>
#include <map>
#include <utility>

using namespace Gardner;

TEST_CASE("An enemy dies too early for as long as one quest is not ready for it")
{
    using enum Story::Fact;
    using enum Story::Relation;
    constexpr Story::Check kChecks[] = {{1, 30, 0, Done, Equal, false}, {1, 0, 0, Completed, Equal, false}, {2, 5, 0, Done, Equal, false}};
    constexpr EarlyDeath kRows[] = {{100, 0, 2}, {200, 0, 2}, {200, 2, 1}, {300, 2, 1}};
    std::map<std::pair<uint32_t, Story::Fact>, int32_t> known;
    const auto early = [&](uint32_t who) { return DiesTooEarly(kRows, kChecks, who, [&](const Story::Check& check) { return known[{check.About, check.Asks}]; }); };

    REQUIRE((early(100) && early(200) && early(300)));
    REQUIRE_FALSE((early(0) || early(99) || early(150) || early(301)));
    known[{1, Done}] = 1;
    REQUIRE_FALSE(early(100));
    REQUIRE((early(200) && early(300))); // The other quest still waits.
    known[{2, Done}] = 1;
    REQUIRE_FALSE((early(200) || early(300)));
    known = {{{1, Completed}, 1}, {{2, Done}, 1}}; // The quest ended without the step.
    REQUIRE_FALSE((early(100) || early(200)));
}

TEST_CASE("Petra waits until this player has freed Melka")
{
    // Her cave never fills again, so her death must not come before the chain that opens the cage.
    constexpr uint32_t kPetra = 0x77C60;
    constexpr uint32_t kQuest = 0x39B3B;
    const auto early = [](const bool aFreed, const bool aOver)
    {
        return DiesTooEarly(Deaths::Early, Deaths::Checks, kPetra, [&](const Story::Check& check)
        {
            REQUIRE(check.About == kQuest);
            return int32_t(check.Asks == Story::Fact::Done ? check.Stage == 20 && aFreed : aOver);
        });
    };
    REQUIRE(early(false, false));
    REQUIRE_FALSE((early(true, false) || early(false, true)));
}

TEST_CASE("The ash spawn at the Attius farm wait until this player is in the fight")
{
    // Three have to die after the fight has begun. Without them the captain never says a word.
    for (const uint32_t spawn : {0x401A565, 0x401A566, 0x401A567})
        for (const bool begun : {false, true})
        {
            const auto fact = [&](const Story::Check& check)
            {
                return int32_t(begun && check.About == 0x4018B13 && check.Asks == Story::Fact::Done && check.Stage == 30);
            };
            REQUIRE(DiesTooEarly(Deaths::Early, Deaths::Checks, spawn, fact) != begun);
        }
}

TEST_CASE("The list of early deaths is in order and complete")
{
    REQUIRE(std::ranges::is_sorted(Deaths::Early, {}, &EarlyDeath::Who));
    for (const auto& row : Deaths::Early)
    {
        REQUIRE(row.Count);
        REQUIRE(row.First + row.Count <= std::size(Deaths::Checks));
        // Nothing done yet, so it is too early for every one of them. Placed enemies have the same number in every game.
        REQUIRE(DiesTooEarly(Deaths::Early, Deaths::Checks, row.Who, [](const Story::Check&) { return 0; }));
        REQUIRE_FALSE(DiesTooEarly(Deaths::Early, Deaths::Checks, row.Who, [](const Story::Check&) { return 1; }));
        REQUIRE(row.Who < 0xFF000000);
    }
}

TEST_CASE("A death is wanted only at the step that waits for it")
{
    constexpr WantedDeath kRows[] = {{100, 1, 20}, {200, 1, 20}, {200, 2, 5}};
    std::map<uint32_t, int32_t> stage;
    const auto wanted = [&](uint32_t who) { return IsWanted(kRows, who, [&](const Story::Check& check) { return check.Asks == Story::Fact::Stage ? stage[check.About] : 99; }); };
    REQUIRE_FALSE((wanted(100) || wanted(200) || wanted(300)));
    stage[1] = 20;
    REQUIRE((wanted(100) && wanted(200)));
    REQUIRE_FALSE((wanted(99) || wanted(101) || wanted(300)));
    stage[1] = 30; // The quest has gone on.
    REQUIRE_FALSE((wanted(100) || wanted(200)));
    stage[2] = 5;
    REQUIRE((wanted(200) && !wanted(100)));
}

TEST_CASE("The list of wanted deaths is in order, and nobody in it is up to the player")
{
    REQUIRE(std::ranges::is_sorted(Deaths::Wanted, {}, &WantedDeath::Who));
    REQUIRE(std::ranges::is_sorted(Deaths::Choices));
    for (const auto& row : Deaths::Wanted)
    {
        REQUIRE((row.Who < 0xFF000000 && row.Quest && row.Stage)); // Nobody has the order at the very beginning.
        REQUIRE_FALSE(std::ranges::binary_search(Deaths::Choices, row.Who));
        REQUIRE(std::ranges::find(Deaths::Early, row.Who, &EarlyDeath::Who) == std::ranges::end(Deaths::Early));
    }
    for (const uint32_t contract : {0x19DE4, 0x19E24, 0xD2AFF}) // the old woman, the beggar, the traitor
        REQUIRE(std::ranges::find(Deaths::Wanted, contract, &WantedDeath::Who) != std::ranges::end(Deaths::Wanted));
    for (const uint32_t choice : {0x3C57D, 0x1E64A, 0x1B12A, 0x2003478, 0x4D6D1}) // the old dragon, the jester
        REQUIRE(std::ranges::binary_search(Deaths::Choices, choice));
}

TEST_CASE("Somebody whom a quest leaves to the player falls for whoever has made the same choice")
{
    REQUIRE(std::ranges::is_sorted(Deaths::Decided, {}, &DecidedDeath::Who));
    const auto decided = [](const uint32_t aWho, auto&& aRead) { return HasDecided(Deaths::Decided, Deaths::Decisions, aWho, aRead); };
    for (const auto& row : Deaths::Decided)
    {
        REQUIRE((row.Count && row.First + row.Count <= std::size(Deaths::Decisions)));
        REQUIRE(std::ranges::binary_search(Deaths::Choices, row.Who));
        const auto own = std::span(Deaths::Decisions).subspan(row.First, row.Count);
        const auto met = [&](const Story::Check& check) { return int32_t(std::ranges::any_of(own, [&](const Story::Check& ask) { return ask.About == check.About && ask.Stage == check.Stage && ask.Asks == check.Asks && ask.Value; })); };
        REQUIRE(decided(row.Who, met));
        REQUIRE_FALSE(decided(row.Who, [](const Story::Check&) { return 0; })); // Nothing has happened yet.
        // Every fact that has to hold counts.
        for (const auto& ask : own)
            if (ask.Value)
                REQUIRE_FALSE(decided(row.Who, [&](const Story::Check& check) { return check.About == ask.About && check.Stage == ask.Stage && check.Asks == ask.Asks ? 0 : met(check); }));
    }
    // The old dragon and the head of the family. No quest remembers a decision about them before they die.
    for (const uint32_t who : {0x3C57D, 0x1BDE8, 0x4D6D1})
        for (const int32_t all : {0, 1})
        {
            REQUIRE(std::ranges::binary_search(Deaths::Choices, who));
            REQUIRE_FALSE(decided(who, [&](const Story::Check&) { return all; }));
        }
}
