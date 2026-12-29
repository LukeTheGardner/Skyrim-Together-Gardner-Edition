#include <catch2/catch.hpp>

#include <Gardner/OpenTakes.h>
#include <deque>
#include <random>

using Gardner::OpenTakes;
using namespace std::chrono_literals;

namespace
{
struct Item
{
    uint32_t ModId{}, BaseId{};
};
const Item gold{0, 0xF}, sword{0, 0x12EB7};
constexpr uint32_t chest = 7;
}

TEST_CASE("The last thing in a chest goes to whom the server counted first", "[gardner.takes]")
{
    OpenTakes takes;
    const auto now = OpenTakes::Clock::now();
    takes.Sent(chest, sword, 1, 1, 1, now);

    SECTION("this player gives theirs back")
    {
        REQUIRE(takes.Meets(chest, sword, 1, 1, 0, 0, now));
        REQUIRE_FALSE(takes.Refused(chest, gold, 1, 1, 0, now));
        REQUIRE_FALSE(takes.Refused(chest + 1, sword, 1, 1, 0, now));
        const auto back = takes.Refused(chest, sword, 1, 1, 0, now);
        REQUIRE(back);
        REQUIRE((back->Count == 1 && back->InBag == 1 && back->Change == 0));
        REQUIRE_FALSE(takes.Refused(chest, sword, 1, 1, 0, now)); // only once
    }
    SECTION("also if the game hung before it could read the answers")
    {
        const bool frame = GENERATE(false, true); // whether the frame looks at the clock before the first message
        const auto after = now + 25s;
        takes.Breathe(now);
        takes.Breathe(now + 16ms);
        if (frame)
            takes.Breathe(after);
        REQUIRE(takes.Meets(chest, sword, 1, 1, 0, 0, after));
        takes.Breathe(after + 16ms);
        REQUIRE(takes.Refused(chest, sword, 1, 1, 0, after + 16ms));
        takes.Sent(chest, gold, 1, 1, 1, after + 16ms);
        for (auto time = after + 32ms; time < after + 11s; time += 16ms)
            takes.Breathe(time);
        REQUIRE_FALSE(takes.Meets(chest, gold, 1, 1, 0, 0, after + 11s)); // but no longer than that while it runs
        // The same for one that is sent before the first frame after the hang.
        const auto later = after + 60s;
        takes.Sent(chest, gold, 1, 1, 1, later);
        for (auto time = later; time < later + 11s; time += 16ms)
            takes.Breathe(time);
        REQUIRE_FALSE(takes.Meets(chest, gold, 1, 1, 0, 0, later + 11s));
    }
    SECTION("a refusal without a partner's take says nothing about the bag")
    {
        REQUIRE_FALSE(takes.Refused(chest, sword, 1, 1, 0, now));
        REQUIRE_FALSE(takes.Meets(chest, sword, 1, 1, 0, 0, now));
    }
    SECTION("nor does a partner's take from a chest that held something else")
    {
        REQUIRE_FALSE(takes.Meets(chest, sword, 1, 3, 0, 0, now));
        REQUIRE_FALSE(takes.Refused(chest, sword, 1, 1, 0, now));
    }
    SECTION("nor one that came after this player's was counted")
    {
        takes.Sent(chest, gold, 2, 10, 2, now);
        REQUIRE_FALSE(takes.Meets(chest, gold, 3, 8, 8, 0, now)); // it fits, so the server knew of the first two
        REQUIRE_FALSE(takes.Refused(chest, gold, 2, 10, 5, now));
    }
    SECTION("nor one from another save, session or time")
    {
        const int why = GENERATE(0, 1, 2);
        REQUIRE(takes.Meets(chest, sword, 1, 1, 0, 0, now));
        why == 0 ? Gardner::g_boundary.SignalLoad() : why == 1 ? Gardner::g_boundary.ChangeLink() : takes.Clear();
        REQUIRE_FALSE(takes.Refused(chest, sword, 1, 1, 0, now));
        takes.Sent(chest, sword, 1, 1, 1, now);
        REQUIRE(takes.Meets(chest, sword, 1, 1, 0, 0, now));
        REQUIRE_FALSE(takes.Refused(chest, sword, 1, 1, 0, now + 11s));
    }
    SECTION("what can't be told apart in the bag stays there, and the chest follows all the same")
    {
        takes.Sent(chest, sword, 1, 4, 3, now);
        takes.Sent(chest, sword, 2, 3, 5, now);
        REQUIRE(takes.Meets(chest, sword, 3, 4, 1, 0, now));
        REQUIRE(takes.Awaits(chest, now));
        REQUIRE_FALSE(takes.Awaits(chest + 1, now));
        auto back = takes.Refused(chest, sword, 1, 4, 1, now);
        REQUIRE((back && back->InBag == 3 && back->Change == 1));
        takes.Keep(chest, sword);
        back = takes.Refused(chest, sword, 2, 3, 2, now);
        REQUIRE((back && back->InBag > 1000000 && 2 + back->Change == 1));
        REQUIRE_FALSE(takes.Awaits(chest, now));
    }
    SECTION("a take that the game has not reported yet counts as well")
    {
        REQUIRE_FALSE(takes.Meets(chest, gold, 1, 1, 1, 0, now));
        REQUIRE(takes.Meets(chest, gold, 1, 1, 0, -1, now));
        takes.Sent(chest, gold, 1, 1, 61, now);
        const auto back = takes.Refused(chest, gold, 1, 1, 0, now);
        REQUIRE(back);
        REQUIRE((back->Count == 1 && back->InBag == 61 && back->Change == 0));
    }
}

TEST_CASE("What is left of a stack is the same again after two hands were in it", "[gardner.takes]")
{
    OpenTakes takes;
    SECTION("the partner takes three of ten, this player five")
    {
        takes.Sent(chest, gold, 5, 10, 25, {});
        REQUIRE(takes.Meets(chest, gold, 3, 10, 5, 0, {}));
        const auto back = takes.Refused(chest, gold, 5, 10, 5, {});
        REQUIRE((back && back->Count == 5 && back->InBag == 25 && 5 + back->Change == 7));
    }
    SECTION("the partner takes them one by one, this player all at once")
    {
        takes.Sent(chest, gold, 10, 10, 10, {});
        REQUIRE(takes.Meets(chest, gold, 1, 10, 0, 0, {}));
        REQUIRE(takes.Meets(chest, gold, 1, 9, 0, 0, {}));
        const auto back = takes.Refused(chest, gold, 10, 10, 0, {});
        REQUIRE((back && back->Change == 8));
        REQUIRE_FALSE(takes.Meets(chest, gold, 1, 8, 8, 0, {})); // From here on it fits.
    }
    SECTION("this player takes them one by one, the partner all at once")
    {
        for (uint32_t i = 0; i != 3; ++i)
            takes.Sent(chest, gold, 1, 3 - i, 3, {}); // all three were in the bag before the first report
        REQUIRE(takes.Meets(chest, gold, 3, 3, 0, 0, {}));
        int32_t here = 0, bag = 3;
        for (uint32_t i = 0; i != 3; ++i)
        {
            const auto back = takes.Refused(chest, gold, 1, 3 - i, here, {});
            REQUIRE((back && back->Count == 1 && back->InBag == bag));
            here += back->Change;
            --bag;
        }
        REQUIRE((here == 0 && bag == 0));
    }
}

// Two players empty one stack at once, in any amounts and with lines of any length. The server counts as the real one does.
TEST_CASE("Two hands in one stack never make more of it", "[gardner.takes]")
{
    struct Change { bool Conflict{}; int32_t Count{}; uint32_t Before{}; int Heard{}; };
    struct Player
    {
        OpenTakes takes;
        int32_t chest{}, bag{}, own{};
        std::deque<Change> out, in;
        int heard{}, counted{}; // how often the partner was counted, as far as this player knows and really
    };
    std::mt19937 rng(41);
    int refused = 0, all = 0, steps = 0;
    for (int run = 0; run != 4000; ++run)
    {
        const int32_t start = 1 + rng() % 12;
        int32_t server = start;
        // A take can fit by chance, although the partner has changed the stack in between. Then no answer comes, and the chest waits for
        // one. The amounts are right all the same.
        bool chance = false;
        Player players[2];
        for (auto& p : players)
        {
            p.chest = start;
            p.own = p.bag = rng() % 5;
        }
        for (int step = 0; step != 60; ++step)
        {
            const size_t who = rng() % 2;
            auto& p = players[who];
            auto& other = players[1 - who];
            switch (rng() % 3)
            {
            case 0:
                if (p.chest && step < 30)
                {
                    const int32_t n = rng() % 2 ? p.chest : 1 + rng() % p.chest;
                    p.out.push_back({false, n, static_cast<uint32_t>(p.chest), p.heard});
                    p.chest -= n;
                    p.bag += n;
                    p.takes.Sent(chest, gold, n, p.out.back().Before, p.bag, {});
                }
                break;
            case 1:
                if (!p.out.empty())
                {
                    auto change = p.out.front();
                    p.out.pop_front();
                    change.Conflict = server != static_cast<int32_t>(change.Before);
                    refused += change.Conflict;
                    if (!change.Conflict)
                    {
                        server -= change.Count;
                        chance |= change.Heard != p.counted;
                        ++other.counted;
                    }
                    (change.Conflict ? p : other).in.push_back(change);
                }
                break;
            default:
                if (p.in.empty())
                    break;
                const auto change = p.in.front();
                p.in.pop_front();
                p.heard += !change.Conflict;
                if (change.Conflict)
                {
                    const auto back = p.takes.Refused(chest, gold, change.Count, change.Before, p.chest, {});
                    REQUIRE((back && p.bag >= back->InBag && p.bag - p.own >= back->Count));
                    p.bag -= back->Count;
                    p.chest += back->Change;
                    REQUIRE(p.chest >= 0);
                }
                else if (!p.takes.Meets(chest, gold, change.Count, change.Before, p.chest, 0, {}))
                {
                    REQUIRE(p.chest == static_cast<int32_t>(change.Before));
                    p.chest -= change.Count;
                }
            }
            if (step == 59)
                for (auto& q : players)
                    if (!q.out.empty() || !q.in.empty())
                        step = 40; // Let everything arrive.
        }
        REQUIRE(server + players[0].bag - players[0].own + players[1].bag - players[1].own == start);
        REQUIRE((chance || (players[0].chest == server && players[1].chest == server)));
        steps += !chance;
        all += server == 0;
    }
    REQUIRE((refused > 1000 && all > 1000 && steps > 3000));
}
