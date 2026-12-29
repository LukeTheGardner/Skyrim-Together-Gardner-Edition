#include <catch2/catch.hpp>
#include <Gardner/Respawn.h>

using namespace std::chrono_literals;
using Gardner::QuestDefeat;

namespace
{
// One player on the ground, in a game of twenty frames a second
struct Fall
{
    QuestDefeat Defeat;
    QuestDefeat::Time Now{1h};
    bool Held{true}, Healed{}, Paused{};

    bool Frame(std::chrono::milliseconds aTime = 50ms) { return Defeat.Advance(Now += aTime, Paused, true, Held, Healed); }
    bool Stand() { return Defeat.Advance(Now += 50ms, Paused, false, Held, Healed); }
    // For how many seconds it stays with the quest, at most the given ones
    double Left(int aSeconds)
    {
        int frames = 0;
        while (frames < aSeconds * 20 && Frame())
            ++frames;
        return frames / 20.;
    }
};
}

TEST_CASE("A quest that ends a defeat itself is given the time for it", "[gardner.respawn]")
{
    // A black book heals them after a few seconds and lets go of them. Getting up takes two more.
    Fall book;
    REQUIRE(book.Frame());
    REQUIRE(book.Left(4) == 4.);
    book.Healed = true;
    book.Held = false;
    REQUIRE(book.Left(2) == 2.);
    REQUIRE_FALSE(book.Stand());

    // It lets go of them a moment before they are healed. Poison may take that once more.
    Fall early;
    early.Frame();
    early.Held = false;
    for (int i = 0; i != 120; ++i)
    {
        early.Healed = i / 15 % 2;
        REQUIRE(early.Frame());
    }

    // Healed at the last moment, they are not struck down again while they get up. But they have to be up some time.
    Fall last;
    last.Frame();
    last.Healed = true;
    REQUIRE(last.Left(2) == 2.);
    last.Healed = false;
    REQUIRE(last.Left(9) == 9.);
    last.Healed = true;
    const double rising = last.Left(60);
    REQUIRE(rising > 2.8);
    REQUIRE(rising < 3.2);
}

TEST_CASE("A quest that does not help loses its hold on a defeat", "[gardner.respawn]")
{
    Fall forgotten;
    REQUIRE(forgotten.Frame());
    const double waited = forgotten.Left(60);
    REQUIRE(waited > 11.8);
    REQUIRE(waited < 12.2);
    // From now on it is an ordinary one, whatever the quest does.
    forgotten.Healed = true;
    REQUIRE_FALSE(forgotten.Frame());

    // The quest was over long ago and only lets go of them now.
    Fall leftover;
    REQUIRE(leftover.Frame());
    leftover.Held = false;
    REQUIRE(leftover.Left(60) < 1.2);
    leftover.Held = true;
    REQUIRE_FALSE(leftover.Frame());

    // Poison takes what the quest gave. That does not go on for ever.
    Fall poisoned;
    poisoned.Frame();
    double both = 0.;
    for (int i = 0; i != 10; ++i)
    {
        poisoned.Healed = !poisoned.Healed;
        both += poisoned.Left(2);
    }
    REQUIRE(both > 11.8);
    REQUIRE(both < 14.2);
}

TEST_CASE("A defeat stays the one of its quest when that takes too long", "[gardner.respawn]")
{
    Fall forgotten;
    forgotten.Frame();
    REQUIRE(forgotten.Left(11) == 11.);
    REQUIRE_FALSE(forgotten.Defeat.Late());
    REQUIRE(forgotten.Left(2) < 1.2);
    REQUIRE(forgotten.Defeat.Late());
    // The quest may let go of them now. It counts until they stand again and still in that moment.
    forgotten.Held = false;
    REQUIRE(forgotten.Left(5) == 0.);
    REQUIRE_FALSE(forgotten.Stand());
    REQUIRE(forgotten.Defeat.Late());
    // The next defeat has nothing to do with it.
    REQUIRE_FALSE(forgotten.Frame());
    REQUIRE_FALSE(forgotten.Defeat.Late());

    // It healed them and let go of them, but they never got up.
    Fall weak;
    weak.Frame();
    weak.Held = false;
    weak.Healed = true;
    REQUIRE(weak.Left(60) < 12.2);
    REQUIRE(weak.Defeat.Late());

    // It let go of somebody whom it had not helped. That one was never decided by the quest.
    Fall leftover;
    leftover.Frame();
    leftover.Held = false;
    leftover.Left(60);
    REQUIRE_FALSE(leftover.Defeat.Late());
}

TEST_CASE("Only time in which a script can run counts against its quest", "[gardner.respawn]")
{
    Fall fall;
    fall.Frame();
    REQUIRE(fall.Left(6) == 6.);
    fall.Paused = true;
    REQUIRE(fall.Left(600) == 600.);
    fall.Paused = false;
    // A loading screen
    REQUIRE(fall.Frame(40s));
    const double waited = fall.Left(60);
    REQUIRE(waited > 5.5);
    REQUIRE(waited < 6.);
}

TEST_CASE("Every other defeat stays an ordinary one", "[gardner.respawn]")
{
    Fall bandit;
    bandit.Held = false;
    REQUIRE_FALSE(bandit.Frame());
    // A quest that takes hold of them only on the ground comes too late.
    bandit.Held = true;
    REQUIRE_FALSE(bandit.Frame());
    REQUIRE_FALSE(bandit.Stand());
    // Every fall is judged anew, with all the time there is.
    for (int i = 0; i != 3; ++i)
    {
        REQUIRE(bandit.Frame());
        REQUIRE(bandit.Left(11) == 11.);
        REQUIRE_FALSE(bandit.Stand());
        REQUIRE_FALSE(bandit.Defeat.Left());
    }
}
