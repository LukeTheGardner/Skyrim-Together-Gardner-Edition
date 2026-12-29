#include <catch2/catch.hpp>
#include <Gardner/StepLog.h>

namespace
{
struct Step
{
    int Quest{};
    std::vector<int> Before{}, Since{};
    int Round{};
    bool Loaded{};
    bool Accepted{};
};

std::vector<int> Told(const Gardner::StepLog<Step>& acLog, std::string_view aName)
{
    std::vector<int> stages;
    for (const auto& entry : acLog.Entries)
        if (entry.Name == aName)
            stages.insert(stages.end(), entry.What.Since.begin(), entry.What.Since.end());
    return stages;
}
}

TEST_CASE("A party remembers what its members have told", "[gardner.step_log]")
{
    Gardner::StepLog<Step> log;
    log.Add("A", {1, {}, {10}});
    log.Add("B", {1, {}, {10}});
    log.Add("A", {1, {10}, {20, 25}});
    log.Add("A", {2, {}, {5}});
    REQUIRE(Told(log, "A") == std::vector{10, 20, 25, 5});
    REQUIRE(Told(log, "B") == std::vector{10});

    SECTION("Whoever loads an older save says some of it again")
    {
        log.Add("A", {1, {10}, {20}});
        REQUIRE(Told(log, "A") == std::vector{10, 5, 20});
        log.Add("A", {1, {}, {10}});
        REQUIRE(Told(log, "A") == std::vector{5, 10});
        REQUIRE(Told(log, "B") == std::vector{10});
    }

    SECTION("The words for a job end with it")
    {
        log.Add("A", {1, {}, {10}, 1}); // It has begun anew.
        REQUIRE(Told(log, "A") == std::vector{5, 10});
        REQUIRE(Told(log, "B") == std::vector{10}); // They may still be at the last one.
        log.Add("B", {1, {10}, {20}});
        log.Add("A", {1, {10}, {}, 1, false, true}); // Now it is in the journal.
        REQUIRE(Told(log, "A") == std::vector{5, 10});
        REQUIRE(Told(log, "B").empty());
        log.Add("A", {1, {10}, {20}, 1});
        REQUIRE(Told(log, "A") == std::vector{5, 10, 20});
        log.Add("B", {1, {}, {10}, 1, false, true}); // The next one is taken on by the other one, who has done one less since they have loaded.
        REQUIRE(Told(log, "A") == std::vector{5});
        REQUIRE(Told(log, "B") == std::vector{10});
    }

    SECTION("Whoever takes on a quest for the first time hears of all that others have said")
    {
        log.Add("B", {1, {}, {10}, 0, false, true});
        REQUIRE(Told(log, "A") == std::vector{10, 20, 25, 5});
        REQUIRE(Told(log, "B") == std::vector{10});
    }

    SECTION("Whoever comes back from an older save says where their quest stands")
    {
        log.Add("A", {1, {10}, {}, 0, true}); // They will say the rest again.
        REQUIRE(Told(log, "A") == std::vector{10, 20, 25, 5});
        log.Add("A", {1, {10, 20, 25, 30}, {}, 0, true});
        REQUIRE(Told(log, "A") == std::vector{10, 20, 25, 5});
        log.Add("A", {1, {10, 40}, {}, 0, true}); // They have gone another way.
        REQUIRE(Told(log, "A") == std::vector{10, 5});
        log.Add("A", {1, {40}, {}, 0, true});
        REQUIRE(Told(log, "A") == std::vector{5});
        REQUIRE(Told(log, "B") == std::vector{10});
        REQUIRE(log.Entries.size() == 2);
    }

    SECTION("Everybody's newest one of each quest is known")
    {
        const auto newest = [&]
        {
            std::vector<int> stages;
            for (size_t i = 0; i < log.Entries.size(); ++i)
                if (!log.HasLater(i))
                    stages.insert(stages.end(), log.Entries[i].What.Since.begin(), log.Entries[i].What.Since.end());
            return stages;
        };
        REQUIRE(newest() == std::vector{10, 20, 25, 5}); // The first one is B's.
        log.Add("B", {1, {10}, {30}});
        REQUIRE(newest() == std::vector{20, 25, 5, 30});
        log.Add("A", {1, {10}, {40}}); // after an older save
        REQUIRE(newest() == std::vector{5, 30, 40});
    }

    SECTION("What the newest one had not done before is over")
    {
        const auto replaces = [](Step aNow, Step aEarlier) { return Gardner::Replaces(aNow, aEarlier); };
        REQUIRE_FALSE(replaces({1, {5, 10, 20}, {30}}, {1, {5}, {10}}));
        REQUIRE_FALSE(replaces({1, {}, {30}}, {1, {}, {}}));
        REQUIRE(replaces({1, {5, 10, 20}, {30}}, {1, {5}, {10, 15}}));
        REQUIRE(replaces({1, {}, {30}}, {1, {}, {10}}));
        REQUIRE(replaces({1, {}, {30}}, {1, {}, {10}, 3}));
        REQUIRE_FALSE(replaces({1, {}, {30}, 4}, {1, {}, {10}, 3}));
        REQUIRE(replaces({1, {}, {10}, 4}, {1, {}, {10}, 3}));
    }

    SECTION("Only the newest ones fit in")
    {
        for (int quest = 100; quest < 100 + int(log.kMost); ++quest)
            log.Add("A", {quest, {}, {quest}});
        REQUIRE(log.Entries.size() == log.kMost);
        REQUIRE(log.Entries.front().What.Quest == 100);
    }
}
