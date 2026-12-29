#include <Gardner/Authority.h>
#include <catch2/catch.hpp>

using namespace Gardner;

TEST_CASE("A fight is a drawn weapon or a recent player hit on a living NPC", "[gardner.authority]")
{
    REQUIRE_FALSE(InFight(false, false, 0, 50000));
    REQUIRE(InFight(false, true, 0, 50000));
    REQUIRE(InFight(false, false, 49000, 50000));
    REQUIRE(InFight(false, false, 50000, 50000));
    REQUIRE(InFight(false, false, 40001, 50000));
    REQUIRE_FALSE(InFight(false, false, 40000, 50000));
    REQUIRE_FALSE(InFight(false, false, 50001, 50000));
    REQUIRE_FALSE(InFight(true, true, 50000, 50000));
}

TEST_CASE("Nobody is hunted for a fight that only the partner was in", "[gardner.authority]")
{
    constexpr uint64_t now = 100000;
    REQUIRE(FightsOn(true, true, 0, 0, now));
    REQUIRE_FALSE(FightsOn(true, false, 0, 0, now)); // no enemy in this save
    REQUIRE_FALSE(FightsOn(false, true, 0, 0, now)); // calm at the partner's
    for (const bool drawn : {false, true})
        for (const bool enemy : {false, true})
        {
            REQUIRE(FightsOn(drawn, enemy, now - 9999, 0, now));
            REQUIRE(FightsOn(drawn, enemy, 0, now - 59999, now));
            REQUIRE(FightsOn(drawn, enemy, now - 10000, now - 60000, now) == (drawn && enemy));
        }
}

TEST_CASE("Only a player whose world stands still loses an NPC, and only to one whose world runs", "[gardner.authority]")
{
    // Nothing is known about a player before the first movement.
    Motion motion;
    REQUIRE_FALSE((motion.Silent(50000) || motion.Playing(50000)));
    // Whoever connects and opens the map at once has said that their world stands still.
    motion.See(7, true, 50000);
    REQUIRE_FALSE((motion.Silent(50500) || motion.Playing(50000)));
    REQUIRE((motion.Silent(50501) && !motion.Playing(50501)));

    motion.See(8, false, 50000);
    REQUIRE((motion.Playing(50000) && motion.Playing(51000)));
    REQUIRE_FALSE((motion.Playing(51001) || motion.Playing(49999)));
    REQUIRE_FALSE((motion.Silent(52500) || motion.Silent(49999)));
    REQUIRE(motion.Silent(52501));

    // An open map is known at once. A glance at it changes nothing.
    motion.See(9, true, 50100);
    REQUIRE_FALSE(motion.Playing(50100));
    REQUIRE_FALSE(motion.Silent(50500));
    REQUIRE(motion.Silent(50501));
    motion.See(10, true, 51000);
    REQUIRE(motion.Silent(51000));
    motion.See(8, false, 51100); // overtaken on the way
    REQUIRE((motion.Silent(51100) && !motion.Playing(51100)));
    motion.See(11, false, 51200);
    REQUIRE((!motion.Silent(51200) && motion.Playing(51200)));
    motion.See(9000, false, 52000);
    motion.See(5000, false, 56000); // the client's clock was set back
    REQUIRE((!motion.Silent(56000) && motion.Playing(56000)));

    // Whoever connects comes from a running world. A loading screen before the first movement is one like any other.
    Motion fresh;
    fresh.See(0, false, 50000);
    REQUIRE_FALSE((fresh.Playing(50000) || fresh.Silent(52500)));
    REQUIRE((fresh.Silent(52501) && !fresh.Playing(52501)));
    fresh.See(7, false, 60000);
    REQUIRE((fresh.Playing(60000) && !fresh.Silent(60000)));

    bool both = false;
    for (const bool paused : {false, true})
        for (uint64_t age = 0; age <= 6000; ++age)
            both |= Motion{50000 - age, 1, paused}.Silent(50000) && Motion{50000 - age, 1, paused}.Playing(50000);
    REQUIRE_FALSE(both);
}

TEST_CASE("Late news counts for a minute and only from the turn that was taken away", "[gardner.authority]")
{
    // Turn 4 was taken at 50000. A partner declined once, so the NPC is in turn 7 by now.
    REQUIRE(LateNews(4, 4, 7, 50000, 50000));
    REQUIRE(LateNews(6, 4, 7, 50000, 109999));
    REQUIRE_FALSE(LateNews(4, 4, 7, 50000, 110000));
    REQUIRE_FALSE(LateNews(4, 4, 7, 50000, 49999));
    REQUIRE_FALSE(LateNews(3, 4, 7, 50000, 50001));
    // The current owner speaks for itself.
    REQUIRE_FALSE(LateNews(7, 4, 7, 50000, 50001));
    REQUIRE_FALSE(LateNews(8, 4, 7, 50000, 50001));
    // Nothing was ever taken.
    REQUIRE_FALSE(LateNews(0, 0, 1, 0, 0));
    REQUIRE_FALSE(LateNews(0, 0, 7, 0, 1000));
}

TEST_CASE("A refusal counts for two seconds", "[gardner.authority]")
{
    REQUIRE_FALSE(RefusalCounts(0, 50000));
    REQUIRE(RefusalCounts(50000, 50000));
    REQUIRE(RefusalCounts(48001, 50000));
    REQUIRE_FALSE(RefusalCounts(48000, 50000));
}

TEST_CASE("Whoever goes on with an own NPC is not offered the shared one for a minute", "[gardner.authority]")
{
    REQUIRE(HasNone(50000, 50000));
    REQUIRE(HasNone(50000, 109999));
    REQUIRE_FALSE(HasNone(50000, 110000));
}
