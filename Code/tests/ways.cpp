#include <catch2/catch.hpp>
#include <Gardner/OpenedWays.h>
#include <Gardner/Ways.h>
#include <deque>
#include <functional>

using namespace Gardner;
using Step = WayKeeper::Step;

namespace
{
// A barrow's gate behind three pillars, a bridge with a lever, the chain that stops blades, spikes that stand open at first,
// a door for a claw, a plain hidden door
constexpr uint32_t Gate = 0x3B9F1, Bridge = 0x9D243, Blades = 0x3AC33, Chain = 0xFDA45, Spikes = 0x6F5E6, Keyhole = 0x4E2B9, Hidden = 0x45F3C;
constexpr uint32_t Pillars[] = {0xAA8CB, 0xAA8CC, 0xAA8CD}, Rings[] = {0x4E2BA, 0x4E2BB, 0x4E2BC};
constexpr uint8_t Shut = ClosedDoor;

const Passage& The(uint32_t aThing)
{
    const auto* pWay = FindPassage(aThing);
    REQUIRE(pWay);
    return *pWay;
}
}

TEST_CASE("Every way has somebody who opens it", "[gardner.ways]")
{
    const auto& all = Passages();
    REQUIRE(all.size() > 400);
    uint32_t last = 0;
    for (const auto& way : all)
    {
        REQUIRE(way.Thing >= last);
        last = way.Thing;
        REQUIRE((way.Opener && way.Gate <= std::size(GateScripts)));
        REQUIRE(FindPassage(way.Thing)->Thing == way.Thing);
        if (way.Pulled)
            REQUIRE((FindMover(way.Opener) && FindMover(way.Opener)->Part == way.Thing));
        // A bridge is raised in a new game, and blades stand still.
        REQUIRE((!way.Blades() || way.Starts));
    }
    for (const auto& picture : Pictures)
    {
        REQUIRE(FindPicture(picture.Thing) == &picture);
        REQUIRE(FindPassage(picture.Way));
        REQUIRE_FALSE(FindPassage(picture.Thing));
    }
    REQUIRE((The(Keyhole).Keyhole() && The(Keyhole).Opener == 0x39647));
    REQUIRE((!The(Gate).Pulled && The(Bridge).Pulled && !GateScripts[The(Bridge).Gate - 1].Good));
    // A pillar with a quest's own puzzle, a statue, a mod's gate and nothing
    for (uint32_t id : {0xF8488u, 0xCDDA4u, 0x0503B9F1u, 0u, UINT32_MAX})
        REQUIRE_FALSE((FindPassage(id) || FindPicture(id)));

    for (int state = 0; state < 256; ++state)
        REQUIRE(ValidWaySign(static_cast<uint8_t>(state)) == ((state >= 0x10 && state <= 0x12) || (state >= 0x20 && state <= 0x22)));
    for (uint8_t state = 0; state < 6; ++state)
        REQUIRE_FALSE(IsWaySign(state)); // of a door
}

TEST_CASE("What opens in one game is told once and opens in the other", "[gardner.ways]")
{
    for (uint32_t thing : {Gate, Bridge, Hidden, Keyhole})
    {
        WayKeeper mine, friends;
        const auto& way = The(thing);
        uint64_t now = 50'000;
        REQUIRE_FALSE(mine.See(way, Shut, now));
        REQUIRE_FALSE(friends.See(way, Shut, now));
        REQUIRE(friends.Next(way, Shut, now) == Step::Wait);
        REQUIRE(mine.See(way, OpenWay, now += 250) == WayOpen);
        REQUIRE_FALSE(mine.See(way, OpenWay, now += 250));

        friends.Hear(thing, WayOpen, now);
        // The partner's own pull arrives by itself. Pulling again while a gate moves can't help it.
        if (way.Pulled)
        {
            REQUIRE(friends.Next(way, Shut, now + 1'000) == Step::Wait);
            now += WayKeeper::kSettle;
        }
        REQUIRE(friends.Next(way, Shut, now) == Step::Act);
        REQUIRE(friends.Next(way, Shut, now + 5'000) == Step::Wait); // on its way
        // The others know already.
        REQUIRE_FALSE(friends.See(way, OpenWay, now += 6'000));
        REQUIRE(friends.Next(way, OpenWay, now) == Step::Wait);
        REQUIRE_FALSE(friends.Wants(thing));

        // Nobody shuts it behind a friend, and nobody opens it again for whoever has shut it.
        REQUIRE_FALSE(mine.See(way, Shut, now += 250));
        REQUIRE(mine.Next(way, Shut, now) == Step::Wait);
        REQUIRE(friends.Next(way, OpenWay, now) == Step::Wait);
        REQUIRE(mine.See(way, OpenWay, now += 60'000) == WayOpen);
    }
}

TEST_CASE("Whoever comes with an open gate brings it along", "[gardner.ways]")
{
    WayKeeper ways;
    REQUIRE(ways.See(The(Gate), OpenWay, 1'000) == WayOpen);
    // It stood open in every game at first, so that says nothing.
    REQUIRE((The(Spikes).Starts && !ways.See(The(Spikes), OpenWay, 1'000)));
    REQUIRE_FALSE(ways.See(The(Spikes), Shut, 2'000));
    REQUIRE(ways.See(The(Spikes), OpenWay, 3'000) == WayOpen);
    // A new party or another save
    ways.Hear(Bridge, WayOpen, 1'000);
    ways.Reset();
    REQUIRE_FALSE(ways.Wants(Bridge));
    REQUIRE(ways.See(The(Gate), OpenWay, 4'000) == WayOpen);
}

TEST_CASE("A gate that will not open is left alone", "[gardner.ways]")
{
    WayKeeper ways;
    uint64_t now = 1'000;
    ways.Hear(Gate, WayOpen, now);
    int tries = 0;
    Step step = Step::Wait;
    for (; step != Step::GiveUp && now < 100'000; now += 250)
        tries += (step = ways.Next(The(Gate), Shut, now)) == Step::Act;
    REQUIRE((tries == WayKeeper::kTries && step == Step::GiveUp && !ways.Wants(Gate)));

    // The own player is pulling already. The second gate has a lever that also sets off something else.
    for (uint32_t gate : {Bridge, 0x27F9Eu})
    {
        ways.Hear(gate, WayOpen, now);
        ways.Pulled(The(gate).Opener, now + 1'000);
        REQUIRE(ways.Next(The(gate), Shut, now + 1'000 + WayKeeper::kPatience - 1) == Step::Wait);
        REQUIRE(ways.Next(The(gate), Shut, now + 1'000 + WayKeeper::kPatience) == Step::Act);
    }

    // However many somebody names
    for (uint32_t i = 1; i < 1000; ++i)
        ways.Hear(i, WayOpen, now);
    REQUIRE_FALSE(ways.Wants(999));
    ways.Hear(999, WayOpen, now + WayKeeper::kForget + 1);
    REQUIRE((ways.Wants(999) && !ways.Wants(1)));
}

TEST_CASE("Nobody pulls again for a gate that a partner's late pull has set going", "[gardner.ways]")
{
    for (uint32_t thing : {Bridge, Hidden, Blades})
    {
        const auto& way = The(thing);
        for (bool newsFirst : {true, false})
        {
            WayKeeper ways;
            uint64_t now = 50'000;
            REQUIRE_FALSE(ways.See(way, Shut, now));
            if (newsFirst)
                ways.Hear(thing, WayOpen, now);
            ways.OnItsWay(thing, now);
            if (!newsFirst)
                ways.Hear(thing, WayOpen, now + 1'000);
            REQUIRE(ways.Next(way, Shut, now + WayKeeper::kPatience - 1) == Step::Wait);
            REQUIRE_FALSE(ways.Moves(thing, now));
            // It did not work, so this game tries by itself. Then a pull of a partner that waits is one too many.
            REQUIRE(ways.Next(way, Shut, now += WayKeeper::kPatience) == Step::Act);
            REQUIRE((ways.Moves(thing, now + WayKeeper::kPatience - 1) && !ways.Moves(thing, now + WayKeeper::kPatience)));
        }
        // Once it has arrived the usual times count again.
        WayKeeper ways;
        ways.OnItsWay(thing, 50'000);
        REQUIRE(ways.See(way, OpenWay, 52'000).has_value() == !way.Blades());
        ways.Hear(thing, WayOpen, 53'000);
        REQUIRE_FALSE(ways.See(way, Shut, 54'000));
        REQUIRE(ways.Next(way, Shut, 53'000 + WayKeeper::kSettle) == Step::Act);
    }
    // A plain door is nobody's way, and nothing is kept for it.
    WayKeeper ways;
    ways.OnItsWay(0x94190, 1'000);
    REQUIRE_FALSE(ways.Moves(0x94190, 1'000));
}

TEST_CASE("Two friends who pull the same chain one after the other both get an open gate", "[gardner.ways]")
{
    for (const auto& passage : Passages())
    {
        if (!passage.Pulled || passage.Blades())
            continue;
        WayKeeper ways;
        (void)ways.See(passage, ClosedDoor, 1'000);
        REQUIRE_FALSE(ways.Opens(passage.Thing, 1'000));
        ways.Pulled(passage.Opener, 1'000);
        REQUIRE((ways.Opens(passage.Thing, 1'000) && ways.Opens(passage.Thing, 5'500)));
        // The friend may shut it again as soon as it stands open here.
        (void)ways.See(passage, OpenWay, 5'600);
        REQUIRE_FALSE(ways.Opens(passage.Thing, 5'600));
        ways.Pulled(passage.Opener, 6'000);
        (void)ways.See(passage, ClosedDoor, 9'000);
        REQUIRE_FALSE(ways.Opens(passage.Thing, 9'000));
        // It never came up, so after a while the friend's pull counts again.
        ways.Pulled(passage.Opener, 20'000);
        REQUIRE_FALSE(ways.Opens(passage.Thing, 20'000 + WayKeeper::kPatience));
        // The same if this game pulls for a friend.
        WayKeeper late;
        (void)late.See(passage, ClosedDoor, 1'000);
        late.Hear(passage.Thing, WayOpen, 1'000);
        REQUIRE_FALSE(late.Opens(passage.Thing, 1'000));
        REQUIRE(late.Next(passage, ClosedDoor, 1'000 + WayKeeper::kSettle) == WayKeeper::Step::Act);
        REQUIRE(late.Opens(passage.Thing, 6'000));
    }
}

TEST_CASE("The chain that stops blades counts for everybody until somebody starts them again", "[gardner.ways]")
{
    WayKeeper mine, friends;
    const auto& way = The(Blades);
    REQUIRE(way.Opener == Chain);
    uint64_t now = 50'000;
    // They start and stop as somebody walks through their box. That is no news.
    for (uint8_t state : {OpenWay, Shut, OpenWay, Shut})
        REQUIRE_FALSE(mine.See(way, state, now += 1'000));
    mine.Pulled(Chain, now += 5'000);
    REQUIRE(mine.See(way, OpenWay, now += 250) == WayOpen);

    REQUIRE_FALSE(friends.See(way, OpenWay, now));
    friends.Hear(Blades, WayOpen, now);
    for (int round = 0; round < 3; ++round)
    {
        // The friend comes later and walks into the box, as often as they like.
        REQUIRE(friends.Next(way, OpenWay, now += 700'000) == Step::Wait);
        REQUIRE_FALSE(friends.See(way, Shut, now));
        REQUIRE(friends.Next(way, Shut, now) == Step::Act);
        REQUIRE_FALSE(friends.See(way, OpenWay, now += 250));
    }
    // Somebody who steps back and in again doesn't wait for long either, but nobody pulls the chain while it still moves.
    REQUIRE(friends.Next(way, Shut, now += 700'000) == Step::Act);
    REQUIRE(friends.Next(way, OpenWay, now + 1'500) == Step::Wait);
    REQUIRE(friends.Next(way, Shut, now + 2'000) == Step::Wait);
    REQUIRE(friends.Next(way, Shut, now + WayKeeper::kSettle) == Step::Act);
    // If a pull has not stopped them, the next one only comes once it has surely failed.
    REQUIRE(friends.Next(way, Shut, now + 3 * WayKeeper::kSettle) == Step::Wait);
    REQUIRE(friends.Next(way, OpenWay, now += 4 * WayKeeper::kSettle) == Step::Wait);
    // Whoever sets them going wants that.
    REQUIRE_FALSE(mine.See(way, OpenWay, now));
    mine.Pulled(Chain, now);
    REQUIRE(mine.See(way, Shut, now + 250) == WayRuns);
    friends.Hear(Blades, WayRuns, now + 250);
    REQUIRE(friends.Next(way, Shut, now + 5'000) == Step::Wait);
    friends.Hear(Blades, WayOpen, now + 6'000);
    friends.Pulled(Chain, now + 7'000);
    REQUIRE(friends.Next(way, Shut, now + 30'000) == Step::Wait);
}

namespace
{
// A pillar or a ring as its script makes it: three pictures, and it hears nothing while it turns. The numbers count from the
// right one.
struct Pillar
{
    int Past{};
    uint64_t Until{}, Time{1'000};
    bool Turn(uint64_t aNow)
    {
        if (aNow < Until)
            return false;
        Past = (Past + 1) % 3;
        Until = aNow + Time;
        return true;
    }
    uint8_t State() const { return Past ? Shut : OpenWay; }
};

struct Side
{
    WayKeeper Ways;
    Pillar Pillars[3];
    uint8_t Gate{Shut};
    int Turns{};
    uint64_t Look{}; // when it looks again
    std::deque<std::pair<uint64_t, std::function<void()>>> News; // on its way from the server
};

// Two or three games with the server between them. Whatever it gets it passes on to everybody in one order.
struct Hall
{
    std::vector<Side> Sides;
    std::deque<std::pair<uint64_t, std::function<void()>>> Server;
    uint64_t Now{100'000}, Lag{0};
    const uint32_t (&Things)[3];

    explicit Hall(int aSides = 2, bool aRings = false)
        : Sides(aSides)
        , Things(aRings ? Rings : Pillars)
    {
        for (int i = 0; i < aSides; ++i)
        {
            Sides[i].Look = Now + 50 * i;
            for (auto& pillar : Sides[i].Pillars)
                pillar.Time = aRings ? 3'000 : 1'000;
        }
    }
    Side& Mine() { return Sides[0]; }
    Side& Friends() { return Sides[1]; }

    bool Use(Side& aSide, int aPillar)
    {
        aSide.Ways.Turn(*FindPicture(Things[aPillar]), Now, false);
        return aSide.Pillars[aPillar].Turn(Now);
    }
    void Run(uint64_t aTime)
    {
        const auto arrive = [this](auto& aNews)
        {
            for (; !aNews.empty() && aNews.front().first <= Now; aNews.pop_front())
                aNews.front().second();
        };
        for (const uint64_t end = Now + aTime; Now < end; Now += 50)
        {
            arrive(Server);
            for (auto& side : Sides)
            {
                arrive(side.News);
                if (Now < side.Look)
                    continue;
                side.Look = Now + 250;
                for (int i = 0; i < 3; ++i)
                    Follow(side, i);
            }
        }
    }
    void Follow(Side& aSide, int aPillar)
    {
        const auto& picture = *FindPicture(Things[aPillar]);
        auto& pillar = aSide.Pillars[aPillar];
        if (const auto sign = aSide.Ways.See(picture, pillar.State(), aSide.Gate, Now))
        {
            REQUIRE(*sign == Turned + pillar.Past); // nothing at all is better than something wrong
            Server.push_back({Now + Lag, [this, &aSide, thing = picture.Thing, sign = *sign]
            {
                for (auto& side : Sides)
                    side.News.push_back({Now + Lag, [this, &side, thing, sign, own = &side == &aSide] { side.Ways.Hear(thing, sign, Now, own); }});
            }});
        }
        if (aSide.Ways.Next(picture, aSide.Gate, Now) != Step::Act)
            return;
        aSide.Ways.Turn(picture, Now, true);
        REQUIRE(pillar.Turn(Now));
        ++aSide.Turns;
    }
    int Turns() const
    {
        int turns = 0;
        for (const auto& side : Sides)
            turns += side.Turns;
        return turns;
    }
    bool Agree() const
    {
        for (const auto& side : Sides)
            for (int i = 0; i < 3; ++i)
                if (side.Pillars[i].Past != Sides[0].Pillars[i].Past)
                    return false;
        return true;
    }
};
}

TEST_CASE("A claw door knows its parts, and what its quest gets by it", "[gardner.ways]")
{
    for (const auto& door : ClawDoors)
    {
        REQUIRE(FindClawDoor(door.Keyhole) == &door);
        REQUIRE((door.Claw && door.Base && The(door.Keyhole).Opener == door.Claw));
        REQUIRE(!door.Quest == !door.Stage);
        REQUIRE(std::count_if(std::begin(Pictures), std::end(Pictures), [&door](const Picture& ring) { return ring.Way == door.Keyhole; }) == 3);
    }
    REQUIRE((FindClawDoor(Keyhole)->Quest == 0x39645 && FindClawDoor(Keyhole)->Stage == 50));
    REQUIRE_FALSE(FindClawDoor(Gate));
}

TEST_CASE("The flag of every gate is a flag", "[gardner.ways]")
{
    for (const auto& script : GateScripts)
    {
        const std::string_view kinds(script.Kinds);
        REQUIRE((script.Flag >= 0 && static_cast<size_t>(script.Flag) < kinds.size() && kinds[script.Flag] == 'b'));
        REQUIRE(kinds.find_first_not_of("osifb") == std::string_view::npos);
    }
}

TEST_CASE("Friends can solve the puzzle of the pillars together", "[gardner.ways]")
{
    // One of them may have turned some before the other came.
    for (int before = 0; before < 9; ++before)
    {
        Hall hall;
        hall.Mine().Pillars[0].Past = before % 3;
        hall.Friends().Pillars[0].Past = before / 3;
        for (auto& side : hall.Sides)
        {
            side.Pillars[1].Past = 1;
            side.Pillars[2].Past = 2;
        }
        hall.Run(1'000);
        // One turns the first, the other one the second.
        for (int turn = 0; turn < 3; ++turn)
        {
            hall.Use(hall.Mine(), 0);
            hall.Use(hall.Friends(), 1);
            hall.Run(15'000);
            REQUIRE(hall.Agree());
        }
        // Nothing goes back and forth.
        const int turns = hall.Turns();
        hall.Run(60'000);
        REQUIRE((hall.Agree() && hall.Turns() == turns));
    }
}

TEST_CASE("A pillar stays where the last player has turned it", "[gardner.ways]")
{
    // The friend's pillar follows, and a moment later the friend turns it on. No older news turns it away again.
    for (int past = 0; past < 3; ++past)
        for (uint64_t later = 1'000; later <= 6'000; later += 50)
        {
            Hall hall;
            for (auto& side : hall.Sides)
                side.Pillars[0].Past = past;
            hall.Run(1'000);
            hall.Use(hall.Mine(), 0);
            hall.Run(later);
            const bool followed = hall.Friends().Pillars[0].Past == (past + 1) % 3, heard = hall.Use(hall.Friends(), 0);
            const int turns = hall.Turns(), shows = hall.Friends().Pillars[0].Past;
            hall.Run(20'000);
            if (!followed || !heard)
                continue;
            REQUIRE((hall.Friends().Turns == 1 && hall.Friends().Pillars[0].Past == shows));
            // Nobody can tell whether a quick second turn away from the right picture still counted.
            if (past || later > 2'700)
                REQUIRE((hall.Agree() && hall.Turns() == turns + 1));
        }
}

TEST_CASE("A ring takes three times as long as a pillar", "[gardner.ways]")
{
    for (int past = 0; past < 3; ++past)
        for (uint64_t pause = 250; pause < 5'000; pause += 250)
        {
            Hall hall(2, true);
            for (auto& side : hall.Sides)
                side.Pillars[0].Past = past;
            hall.Run(1'000);
            // Whoever uses it again while it still turns has turned it once.
            hall.Use(hall.Mine(), 0);
            hall.Run(pause);
            REQUIRE(hall.Use(hall.Mine(), 0) == (pause >= 3'000));
            hall.Run(30'000);
            CAPTURE(past, pause, hall.Mine().Pillars[0].Past, hall.Friends().Pillars[0].Past);
            REQUIRE((hall.Agree() || (!past && pause >= 3'000 && pause < 3'500)));
        }
}

TEST_CASE("Turning quickly or at the same time ends with the same pictures", "[gardner.ways]")
{
    for (uint64_t pause : {250ull, 500ull, 750ull, 1'000ull, 1'250ull, 1'500ull, 2'000ull})
        for (int past = 0; past < 3; ++past)
        {
            Hall hall;
            for (auto& side : hall.Sides)
                side.Pillars[0].Past = past;
            hall.Run(1'000);
            hall.Use(hall.Mine(), 0);
            hall.Run(pause);
            hall.Use(hall.Mine(), 0);
            hall.Run(20'000);
            // Two quick ones away from the right picture leave open whether the second counted. The next one puts that right.
            CAPTURE(past, pause, hall.Mine().Pillars[0].Past, hall.Friends().Pillars[0].Past);
            REQUIRE((hall.Agree() || (!past && pause >= 1'000 && pause < 1'500)));
            hall.Use(hall.Mine(), 0);
            hall.Run(20'000);
            REQUIRE(hall.Agree());
        }

    // Two or three friends at the same pillar, each as quickly as they like, near the server and far away from it
    uint32_t dice = 1;
    const auto roll = [&dice](uint32_t aSides) { return (dice = dice * 1'664'525 + 1'013'904'223) / 65'536 % aSides; };
    int apart[2]{};
    for (int round = 0; round < 6'000; ++round)
    {
        const bool quick = round % 2, rings = round % 5 == 0;
        Hall hall(2 + round % 3 / 2, rings);
        hall.Lag = 50 * roll(9);
        const int past = roll(3);
        for (auto& side : hall.Sides)
        {
            side.Pillars[0].Past = past;
            side.Look += 50 * roll(5);
        }
        hall.Run(1'000);
        std::vector<uint64_t> next(hall.Sides.size());
        std::vector<uint32_t> left(hall.Sides.size());
        for (size_t i = 0; i < next.size(); ++i)
            next[i] = hall.Now + 50 * roll(60), left[i] = 1 + roll(3);
        for (int i = 0; i < 600; ++i, hall.Run(50))
            for (size_t who = 0; who < next.size(); ++who)
                if (left[who] && hall.Now >= next[who])
                {
                    hall.Use(hall.Sides[who], 0);
                    --left[who];
                    next[who] = hall.Now + 50 * ((quick ? 4 : rings ? 72 : 32) + roll(48));
                }
        hall.Run(40'000);
        const int turns = hall.Turns();
        hall.Run(10'000);
        REQUIRE(hall.Turns() == turns);
        if (!hall.Agree())
        {
            // One more turn brings them together again, whoever makes it.
            ++apart[quick];
            REQUIRE(hall.Use(hall.Sides[roll(static_cast<uint32_t>(hall.Sides.size()))], 0));
            hall.Run(30'000);
            REQUIRE(hall.Agree());
        }
    }
    CAPTURE(apart[0], apart[1]);
    REQUIRE((apart[0] < 40 && apart[1] < 250));
}

TEST_CASE("A pillar's script can be late or hear nothing", "[gardner.ways]")
{
    const auto& picture = *FindPicture(Pillars[0]);
    for (bool hears : {true, false})
    {
        WayKeeper ways;
        uint64_t now = 50'000;
        REQUIRE_FALSE(ways.See(picture, OpenWay, Shut, now));
        ways.Turn(picture, now, false);
        REQUIRE_FALSE(ways.See(picture, OpenWay, Shut, now + 750));
        const auto sign = ways.See(picture, hears ? Shut : OpenWay, Shut, now + 1'000);
        REQUIRE(sign == (hears ? std::optional<uint8_t>(Turned + 1) : std::nullopt));
        // It has not moved, so there is nothing to tell, and the next turn counts from there.
        REQUIRE_FALSE(ways.See(picture, hears ? Shut : OpenWay, Shut, now + 2'000));
        ways.Turn(picture, now += 3'000, false);
        REQUIRE(ways.See(picture, Shut, Shut, now + 750) == Turned + (hears ? 2 : 1));
    }
}

TEST_CASE("News that never comes back stops nobody from following", "[gardner.ways]")
{
    WayKeeper ways;
    const auto& picture = *FindPicture(Pillars[0]);
    uint64_t now = 50'000;
    REQUIRE_FALSE(ways.See(picture, OpenWay, Shut, now));
    ways.Turn(picture, now, false);
    REQUIRE(ways.See(picture, Shut, Shut, now += 1'000) == Turned + 1);
    // Older than the own turn
    ways.Hear(picture.Thing, Turned, now + 100);
    REQUIRE(ways.Next(picture, Shut, now + 3'000) == Step::Wait);
    ways.Hear(picture.Thing, Turned, now + WayKeeper::kEcho);
    REQUIRE(ways.Next(picture, Shut, now + WayKeeper::kEcho) == Step::Act);
}

TEST_CASE("Nobody turns a pillar once their own way is open", "[gardner.ways]")
{
    // The script would shut the gate again, with this player behind it.
    Hall hall;
    hall.Run(1'000);
    hall.Friends().Gate = OpenWay;
    hall.Use(hall.Mine(), 0);
    hall.Run(30'000);
    REQUIRE((hall.Friends().Turns == 0 && !hall.Friends().Ways.Wants(Pillars[0])));
    // Neither do they tell anybody how theirs stand now.
    hall.Use(hall.Friends(), 1);
    hall.Run(30'000);
    REQUIRE((hall.Mine().Turns == 0 && hall.Mine().Pillars[1].Past == 0));
}

TEST_CASE("Nothing turns and nothing is told as long as the gate behind a pillar says nothing", "[gardner.ways]")
{
    const auto& picture = *FindPicture(Pillars[0]);
    constexpr uint8_t Unknown = 0;
    for (uint8_t gate : {OpenWay, Shut})
    {
        // The friend has turned theirs.
        WayKeeper ways;
        uint64_t now = 50'000;
        REQUIRE_FALSE(ways.See(picture, OpenWay, Unknown, now));
        ways.Hear(picture.Thing, Turned + 1, now);
        ways.Hear(picture.Thing, Turned + 2, now);
        for (int look = 0; look < 400; ++look)
            REQUIRE((ways.Next(picture, Unknown, now += 250) == Step::Wait && ways.Wants(picture.Thing)));
        // The last one of these turns still counts, unless the gate has been open all the time.
        REQUIRE(ways.Next(picture, gate, now) == (gate == Shut ? Step::Act : Step::Wait));
        REQUIRE(ways.Wants(picture.Thing) == (gate == Shut));

        // The own player has turned it.
        WayKeeper mine;
        REQUIRE_FALSE(mine.See(picture, OpenWay, Unknown, now));
        mine.Turn(picture, now, false);
        for (int look = 0; look < 40; ++look)
            REQUIRE_FALSE(mine.See(picture, Shut, Unknown, now += 1'000));
        REQUIRE(mine.See(picture, Shut, gate, now) == (gate == Shut ? std::optional<uint8_t>(Turned + 1) : std::nullopt));
        REQUIRE_FALSE(mine.See(picture, Shut, Shut, now += 1'000));
        // If a friend turns it on before that, theirs is the last word.
        mine.Turn(picture, now += 3'000, false);
        REQUIRE_FALSE(mine.See(picture, Shut, Unknown, now += 1'000));
        mine.Hear(picture.Thing, Turned, now);
        REQUIRE_FALSE(mine.See(picture, Shut, Shut, now += 1'000));
        REQUIRE((mine.Wants(picture.Thing) && mine.Next(picture, Shut, now) == Step::Act));
    }
}

TEST_CASE("A question about a place comes again until the server has answered it", "[gardner.ways]")
{
    WayQuestions questions;
    constexpr uint32_t Barrow = 0x371DE, Next = 0x371DD;
    std::vector<uint64_t> asked;
    for (uint64_t now = 0; now <= 600'000; now += 250)
        if (questions.Due(Barrow, Gate, now))
            asked.push_back(now);
    REQUIRE((asked.size() < 25 && std::vector(asked.begin(), asked.begin() + 6) == std::vector<uint64_t>{0, 2'000, 6'000, 14'000, 30'000, 62'000}));
    REQUIRE_FALSE((questions.Answered(Barrow) || questions.Answered(Next)));

    // The answer to another question doesn't count, and one place says nothing about another.
    questions.Answer(Bridge);
    REQUIRE_FALSE(questions.Answered(Barrow));
    REQUIRE(questions.Due(Next, Keyhole, 600'000));
    questions.Answer(Gate);
    REQUIRE((questions.Answered(Barrow) && !questions.Answered(Next)));
    for (uint64_t now = 600'000; now <= 4'000'000; now += 250)
        REQUIRE_FALSE(questions.Due(Barrow, Gate, now));

    // As long as it can't even go out it is tried as often as at first.
    asked.clear();
    for (uint64_t now = 0; now <= 20'000; now += 250)
        if (questions.Due(Blades, Blades, now))
        {
            asked.push_back(now);
            questions.Unsent(Blades);
        }
    REQUIRE(asked.size() == 11);

    // The next visit asks anew. An answer that is late for the one before says nothing then.
    questions.Keep([](uint32_t aCell) { return aCell == Next; });
    questions.Answer(Keyhole);
    questions.Answer(Gate);
    REQUIRE((questions.Answered(Next) && !questions.Answered(Barrow) && questions.Due(Barrow, Gate, 4'000'000)));
    questions.Reset();
    REQUIRE(questions.Due(Next, Keyhole, 4'000'000));
}

TEST_CASE("On the way back only what the server still says counts", "[gardner.ways]")
{
    WayKeeper ways;
    uint64_t now = 50'000;
    for (uint32_t thing : {Blades, Keyhole, Bridge})
        ways.Hear(thing, WayOpen, now);
    ways.Hear(Rings[0], Turned, now);
    ways.Drop([](uint32_t aThing) { return aThing != Bridge; }, now);
    REQUIRE((ways.Wants(Bridge) && !ways.Wants(Blades) && !ways.Wants(Keyhole) && !ways.Wants(Rings[0])));
    REQUIRE(ways.Next(The(Blades), Shut, now += 60'000) == Step::Wait);
    // The claw door is still open for the party, the blades run again.
    ways.Hear(Keyhole, WayOpen, now, true);
    REQUIRE((ways.Next(The(Keyhole), Shut, now) == Step::Act && ways.Next(The(Blades), Shut, now) == Step::Wait));

    WayQuestions questions;
    REQUIRE(questions.IsNew(Blades));
    REQUIRE((questions.Due(Blades, Blades, now) && !questions.IsNew(Blades)));
    questions.Unsent(Blades);
    REQUIRE_FALSE(questions.IsNew(Blades));
    questions.Reset();
    REQUIRE(questions.IsNew(Blades));
}

TEST_CASE("News that did not go out is said once more", "[gardner.ways]")
{
    for (uint32_t thing : {Gate, Bridge, Spikes, Blades})
    {
        const auto& way = The(thing);
        WayKeeper ways;
        uint64_t now = 50'000;
        REQUIRE_FALSE(ways.See(way, Shut, now));
        ways.Pulled(way.Opener, now);
        for (int i = 0; i < 5; ++i)
        {
            REQUIRE(ways.See(way, OpenWay, now += 2'000) == WayOpen);
            ways.Unsaid(way, now);
        }
        REQUIRE(ways.See(way, OpenWay, now += 2'000) == WayOpen);
        REQUIRE_FALSE(ways.See(way, OpenWay, now += 2'000));
        // Shut again in the meantime, so there is nothing left to say.
        REQUIRE_FALSE(ways.See(way, Shut, now += 60'000));
        ways.Pulled(way.Opener, now);
        REQUIRE(ways.See(way, OpenWay, now += 1'000) == WayOpen);
        ways.Unsaid(way, now);
        REQUIRE_FALSE(ways.See(way, Shut, now += 1'000));
    }
    // Blades that run again are news as well.
    WayKeeper blades;
    REQUIRE_FALSE(blades.See(The(Blades), OpenWay, 1'000));
    blades.Pulled(Chain, 1'000);
    REQUIRE(blades.See(The(Blades), Shut, 2'000) == WayRuns);
    blades.Unsaid(The(Blades), 2'000);
    REQUIRE(blades.See(The(Blades), Shut, 4'000) == WayRuns);

    // The turn of a pillar, unless a friend has turned it since.
    const auto& picture = *FindPicture(Pillars[0]);
    for (bool friends : {false, true})
    {
        WayKeeper ways;
        uint64_t now = 50'000;
        REQUIRE_FALSE(ways.See(picture, OpenWay, Shut, now));
        ways.Turn(picture, now, false);
        REQUIRE(ways.See(picture, Shut, Shut, now += 1'000) == Turned + 1);
        ways.Unsaid(picture);
        if (friends)
            ways.Hear(picture.Thing, Turned + 2, now += 100);
        REQUIRE(ways.See(picture, Shut, Shut, now += 2'000) == (friends ? std::nullopt : std::optional<uint8_t>(Turned + 1)));
        REQUIRE(ways.Next(picture, Shut, now) == (friends ? Step::Act : Step::Wait));
    }
}

TEST_CASE("The server remembers for ten days what a party has opened", "[gardner.ways]")
{
    OpenedWays ways;
    constexpr uint64_t cell = 0x371DE, other = 0x3C0D0;
    const auto count = [&](uint64_t aCell, double aHours)
    {
        std::map<uint64_t, uint8_t> found;
        ways.Each(aCell, aHours, [&](uint64_t aThing, uint8_t aSign) { found[aThing] = aSign; });
        return found;
    };
    ways.Record(Gate, cell, WayOpen, 5.);
    ways.Record(Pillars[0], cell, Turned + 1, 5.);
    ways.Record(Pillars[0], cell, Turned, 6.);
    ways.Record(Blades, cell, WayOpen, 100.);
    REQUIRE(count(cell, 100.) == std::map<uint64_t, uint8_t>{{Gate, WayOpen}, {Pillars[0], Turned}, {Blades, WayOpen}});
    REQUIRE(count(other, 100.).empty());
    ways.Record(Blades, cell, WayRuns, 101.);
    REQUIRE(count(cell, 245.5) == std::map<uint64_t, uint8_t>{{Pillars[0], Turned}});
    REQUIRE(count(cell, 246.).empty());

    // A question and a door's own state are nothing to remember, and there is an end to it.
    for (uint8_t sign : {uint8_t{0}, OpenWay, uint8_t{WayAsk}, uint8_t{0x1F}, uint8_t{Turned + 3}, uint8_t{255}})
        ways.Record(0x999, cell, sign, 300.);
    REQUIRE(count(cell, 300.).empty());
    for (uint32_t i = 1; i < 5'000; ++i)
        ways.Record(i, cell, WayOpen, 300.);
    REQUIRE(count(cell, 300.).size() == OpenedWays::kMost);
    ways.Record(Gate, cell, WayOpen, 600.);
    REQUIRE(count(cell, 600.) == std::map<uint64_t, uint8_t>{{Gate, WayOpen}});
}

TEST_CASE("A gate that this player has pulled up has time to arrive, whenever the party says that it is open", "[gardner.ways]")
{
    for (uint32_t thing : {Bridge, Spikes, Hidden})
    {
        const auto& way = The(thing);
        for (bool newsFirst : {true, false})
        {
            WayKeeper ways;
            uint64_t now = 50'000;
            REQUIRE_FALSE(ways.See(way, Shut, now));
            if (newsFirst)
                ways.Hear(thing, WayOpen, now);
            ways.Pulled(way.Opener, now);
            if (!newsFirst)
                ways.Hear(thing, WayOpen, now + 1'000);
            REQUIRE(ways.Next(way, Shut, now + WayKeeper::kPatience - 1) == Step::Wait);
            REQUIRE(ways.Next(way, Shut, now + WayKeeper::kPatience) == Step::Act);
        }
        // Whoever has just shut theirs does not wait longer than usual once a friend opens it.
        WayKeeper ways;
        REQUIRE(ways.See(way, OpenWay, 50'000).has_value() == !way.Starts);
        ways.Pulled(way.Opener, 50'000);
        REQUIRE_FALSE(ways.See(way, Shut, 53'000));
        ways.Hear(thing, WayOpen, 54'000);
        REQUIRE(ways.Next(way, Shut, 54'000 + WayKeeper::kSettle) == Step::Act);
    }
}

TEST_CASE("A door that a friend has shut again by hand is not opened any more", "[gardner.ways]")
{
    const auto& door = The(Hidden);
    WayKeeper ways;
    uint64_t now = 50'000;
    REQUIRE_FALSE(ways.See(door, Shut, now));
    ways.Hear(Hidden, WayOpen, now);
    ways.Hear(Bridge, WayOpen, now);
    ways.Shut(Hidden);
    REQUIRE((!ways.Wants(Hidden) && ways.Wants(Bridge) && ways.Next(door, Shut, now += 60'000) == Step::Wait));
    // The next time it counts again.
    ways.Hear(Hidden, WayOpen, now);
    REQUIRE(ways.Next(door, Shut, now + WayKeeper::kSettle) == Step::Act);
}

TEST_CASE("Blades that this player sets going do not stop because a friend had stopped them before", "[gardner.ways]")
{
    const auto& blades = The(Blades);
    for (bool own : {true, false})
        for (int looks : {0, 5})
        {
            WayKeeper ways;
            uint64_t now = 50'000;
            REQUIRE_FALSE(ways.See(blades, OpenWay, now));
            ways.Pulled(Chain, now);
            for (int i = 0; i < looks; ++i)
            {
                REQUIRE(ways.See(blades, Shut, now += 250) == WayRuns);
                ways.Unsaid(blades, now);
            }
            ways.Hear(Blades, WayOpen, now, own);
            REQUIRE((ways.See(blades, Shut, now += 250) == WayRuns && !ways.Wants(Blades)));
            REQUIRE(ways.Next(blades, Shut, now += 60'000) == Step::Wait);
            // What a friend does after that counts again, and so does whoever stops them here.
            ways.Hear(Blades, WayOpen, now);
            ways.Pulled(Chain, now);
            ways.Hear(Blades, WayOpen, now);
            REQUIRE((ways.See(blades, OpenWay, now += 250) == WayOpen && ways.Wants(Blades)));
        }
}

TEST_CASE("What this player has turned meanwhile counts more than the answer about the place", "[gardner.ways]")
{
    const auto& picture = *FindPicture(Pillars[0]);
    constexpr uint8_t Unknown = 0;
    for (int turns = 1; turns < 4; ++turns)
        for (bool moving : {true, false})
        {
            WayKeeper ways;
            uint64_t now = 50'000;
            REQUIRE_FALSE(ways.See(picture, OpenWay, Unknown, now));
            for (int i = 0; i < turns; ++i)
                ways.Turn(picture, now += 3'000, false);
            const uint8_t shows = turns == 3 ? OpenWay : Shut;
            if (!moving)
                REQUIRE_FALSE(ways.See(picture, shows, Unknown, now += 1'000));
            // The answer is what a friend has left here before that. It carries this player's own number.
            ways.Hear(picture.Thing, Turned + 2, now, true);
            now += 1'000;
            // The third turn shows the picture from before, so there is nothing to tell.
            REQUIRE(ways.See(picture, shows, Shut, now) == (turns == 3 ? std::nullopt : std::optional<uint8_t>(Turned + turns)));
            REQUIRE(ways.Next(picture, Shut, now += 1'000) == (turns == 3 ? Step::Act : Step::Wait));
        }

    // Nobody knows which one shows after a turn right behind the door. Then the answer decides.
    WayKeeper unsure;
    unsure.Turn(picture, 50'000, false);
    REQUIRE_FALSE(unsure.See(picture, Shut, Unknown, 52'000));
    unsure.Hear(picture.Thing, Turned, 52'000, true);
    REQUIRE_FALSE(unsure.See(picture, Shut, Shut, 53'000));
    REQUIRE(unsure.Next(picture, Shut, 53'000) == Step::Act);

    // On the next visit the answer is newer than a turn from before that. If it does not name the pillar, the turn is still news.
    for (uint64_t came : {40'000, 60'000})
        for (bool named : {true, false})
        {
            WayKeeper ways;
            REQUIRE_FALSE(ways.See(picture, OpenWay, Shut, 50'000));
            ways.Turn(picture, 50'000, false);
            ways.Drop([](uint32_t) { return true; }, came);
            REQUIRE_FALSE(ways.See(picture, Shut, Unknown, 70'000));
            if (named)
                ways.Hear(picture.Thing, Turned + 2, 70'000, true);
            REQUIRE(ways.See(picture, Shut, Shut, 70'250).has_value() == (came < 50'000 || !named));
            REQUIRE(ways.Next(picture, Shut, 70'250) == (came > 50'000 && named ? Step::Act : Step::Wait));
        }
}
