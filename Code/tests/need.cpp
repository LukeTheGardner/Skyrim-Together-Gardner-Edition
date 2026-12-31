#include <catch2/catch.hpp>

#include <Gardner/Need.h>
#include <set>

#include <limits>

using namespace Gardner;

TEST_CASE("Enemies fall for the whole party and friends only where they were killed")
{
    REQUIRE_FALSE(LivesOn({}));                                                   // a guard or a deer
    REQUIRE_FALSE(LivesOn({.Enemy = true}));                                      // a bandit
    REQUIRE_FALSE(LivesOn({.Enemy = true, .Named = true}));                       // a bandit chief with a name
    REQUIRE_FALSE(LivesOn({.Enemy = true, .Named = true, .Cast = true}));         // whom a quest wants dead
    REQUIRE(LivesOn({.Named = true}));                                            // a merchant
    REQUIRE(LivesOn({.Cast = true}));                                             // a soldier with a part in a quest
    REQUIRE(LivesOn({.Company = true}));                                          // a hired sword
    REQUIRE(LivesOn({.Essential = true}));
    REQUIRE(LivesOn({.Essential = true, .Enemy = true, .Named = true, .Cast = true})); // the story still needs this enemy
    REQUIRE_FALSE(LivesOn({.Copied = true, .Essential = true, .Named = true, .Cast = true, .Company = true}));
    // An enemy whom this save's quest does not know yet, and a double of the partner's one
    REQUIRE(LivesOn({.Enemy = true, .Early = true}));
    REQUIRE(LivesOn({.Enemy = true, .Named = true, .Cast = true, .Early = true}));
    REQUIRE_FALSE(LivesOn({.Copied = true, .Enemy = true, .Early = true}));
    // Two players with the same order carry it out together, once the story lets that person die.
    REQUIRE_FALSE(LivesOn({.Named = true, .Cast = true, .Wanted = true}));
    REQUIRE(LivesOn({.Essential = true, .Named = true, .Cast = true, .Wanted = true}));
    // Whom a player may spare is up to that player, even if they fight at the moment.
    for (const bool enemy : {false, true})
        REQUIRE(LivesOn({.Enemy = enemy, .Named = true, .Cast = true, .Choice = true}));
    REQUIRE_FALSE(LivesOn({.Copied = true, .Enemy = true, .Choice = true}));
}

TEST_CASE("Only somebody this save knows can have a life of their own in it")
{
    REQUIRE_FALSE(Matters({}));
    REQUIRE_FALSE(Matters({.Enemy = true}));
    REQUIRE(Matters({.Enemy = true, .Named = true}));
    REQUIRE(Matters({.Enemy = true, .Cast = true}));
    REQUIRE(Matters({.Company = true}));
    REQUIRE(Matters({.Essential = true}));
    REQUIRE_FALSE(Matters({.Copied = true, .Named = true}));
}

TEST_CASE("Only a body that nobody will miss may be marked")
{
    for (const bool leveled : {false, true})
    {
        REQUIRE(Faceless({}, leveled) == leveled);                       // a hold guard, or a farmer with a fixed place
        REQUIRE(Faceless({.Enemy = true}, leveled) == leveled);          // a guard at war with this player
        REQUIRE_FALSE(Faceless({.Named = true}, leveled));
        REQUIRE_FALSE(Faceless({.Cast = true}, leveled));                // a guard with a part in a quest
        REQUIRE_FALSE(Faceless({.Essential = true}, leveled));
        REQUIRE_FALSE(Faceless({.Company = true}, leveled));
        REQUIRE(Faceless({.Copied = true}, leveled));                    // a body that comes and goes with the partner
        REQUIRE(Faceless({.Copied = true, .Cast = true}, leveled));
        REQUIRE_FALSE(Faceless({.Copied = true, .Named = true}, leveled)); // made from the record of somebody in this save
    }
}

TEST_CASE("Two players can have the same companion")
{
    using enum Need;
    REQUIRE(KeepsBoth(Company, true, true));
    REQUIRE(KeepsBoth(Story, false, true));  // at home for a quest while the partner's one travels
    REQUIRE(KeepsBoth(Story, true, false));
    REQUIRE_FALSE(KeepsBoth(Story, false, false)); // a merchant whom both talk to stays private for a moment
    for (const auto need : {None, Grudge, Fight}) // sent home, or an enemy whom the party fights together
        for (const bool along : {false, true})
            REQUIRE_FALSE(KeepsBoth(need, along, true));
}

TEST_CASE("Each game says why it needs somebody")
{
    using enum Need;
    REQUIRE(NeedOf({}, {}) == None);
    REQUIRE(NeedOf({.Named = true}, {}) == None);                               // a merchant nobody talks to
    REQUIRE(NeedOf({.Essential = true, .Named = true, .Cast = true}, {}) == None);
    REQUIRE(NeedOf({.Named = true}, {.Busy = true}) == Story);
    REQUIRE(NeedOf({.Named = true}, {.Sent = true}) == Story);
    REQUIRE(NeedOf({.Company = true}, {}) == Company);
    REQUIRE(NeedOf({.Company = true}, {.Struck = true}) == Company);            // a stray blow
    REQUIRE(NeedOf({.Company = true}, {.Sent = true}) == Story);
    REQUIRE(NeedOf({.Enemy = true}, {}) == Grudge);                             // a bandit
    REQUIRE(NeedOf({.Named = true}, {.Struck = true}) == Grudge);
    REQUIRE(NeedOf({}, {.Owed = true}) == Grudge);
    REQUIRE(NeedOf({.Enemy = true, .Named = true}, {}) == Fight);
    REQUIRE(NeedOf({.Enemy = true, .Cast = true}, {.Sent = true}) == Fight);    // a boss waits in his hall
    REQUIRE(NeedOf({.Enemy = true, .Cast = true}, {.Busy = true}) == Story);    // and has something to say first
    REQUIRE(NeedOf({.Enemy = true, .Cast = true}, {.Busy = true, .Fighting = true}) == Fight);
    REQUIRE(NeedOf({.Named = true}, {.Busy = true, .Fighting = true}) == Story); // a friend who fights wolves
    REQUIRE(NeedOf({.Enemy = true, .Named = true, .Cast = true}, {.Fighting = true, .Led = true}) == Story); // Harkon
    REQUIRE(NeedOf({.Cast = true}, {.Led = true}) == Story);                    // a dragon that this player rides
    REQUIRE(NeedOf({.Enemy = true, .Named = true, .Cast = true, .Early = true}, {.Fighting = true}) == None); // the partner's quest is ready
    REQUIRE(NeedOf({.Enemy = true, .Cast = true, .Early = true}, {.Busy = true}) == Story);
    // Somebody whom only a partner's save has. This one needs them for nothing but a talk or a scene.
    REQUIRE(NeedOf({.Copied = true, .Enemy = true, .Company = true}, {true, true, true, true, true, true, true}) == None);
    REQUIRE(NeedOf({.Copied = true, .Essential = true, .Named = true, .Cast = true, .Company = true}, {.Fighting = true, .Sent = true, .Struck = true, .Owed = true, .Led = true}) == None);
    REQUIRE(NeedOf({.Copied = true, .Named = true}, {.Busy = true}) == Story);
}

TEST_CASE("Two players with the same contract have one victim between them")
{
    using enum Need;
    constexpr Bond victim{.Named = true, .Cast = true, .Wanted = true};
    REQUIRE(NeedOf(victim, {}) == Fight);
    // The quest that wants them dead mostly tells them where to be as well.
    REQUIRE(NeedOf(victim, {.Sent = true}) == Fight);
    REQUIRE(Settle(NeedOf(victim, {.Sent = true}), NeedOf(victim, {.Sent = true})) == Outcome::Stay);
    // The game with the contract runs them, and a partner whose own quest leads them keeps another one.
    REQUIRE(Settle(NeedOf({.Named = true}, {}), NeedOf(victim, {.Sent = true})) == Outcome::Take);
    REQUIRE(Settle(NeedOf({.Named = true, .Cast = true}, {.Sent = true}), NeedOf(victim, {.Sent = true})) == Outcome::Part);
    REQUIRE(NeedOf(victim, {.Busy = true, .Sent = true}) == Story); // They still have something to say to this player.
    REQUIRE(NeedOf({.Copied = true, .Wanted = true}, {.Sent = true}) == None);
}

TEST_CASE("Bandits who talk among themselves are enemies of the whole party")
{
    using enum Need;
    REQUIRE(NeedOf({.Enemy = true}, {.Busy = true, .Chats = true}) == Grudge);
    REQUIRE(NeedOf({.Enemy = true, .Cast = true}, {.Busy = true, .Chats = true}) == Fight);
    REQUIRE(NeedOf({.Enemy = true, .Cast = true}, {.Busy = true, .Fighting = true, .Chats = true}) == Fight);
    // Somebody whom a quest knows by name, leads or can't lose yet, or who is no enemy
    REQUIRE(NeedOf({.Enemy = true, .Named = true}, {.Busy = true, .Chats = true}) == Story);
    REQUIRE(NeedOf({.Essential = true, .Enemy = true}, {.Busy = true, .Chats = true}) == Story);
    REQUIRE(NeedOf({.Enemy = true, .Early = true}, {.Busy = true, .Chats = true}) == Story);
    REQUIRE(NeedOf({.Enemy = true}, {.Busy = true, .Led = true, .Chats = true}) == Story);
    REQUIRE(NeedOf({.Cast = true}, {.Busy = true, .Chats = true}) == Story);
}

TEST_CASE("Two games agree about somebody they both need")
{
    using enum Need;
    using enum Outcome;
    constexpr Need kAll[] = {None, Grudge, Fight, Company, Story};
    constexpr Outcome kExpected[5][5] = {
        // the other game: None, Grudge, Fight, Company, Story
        {Stay, Take, Take, Take, Take}, // the owner's game: None
        {Stay, Stay, Stay, Take, Part}, // Grudge
        {Stay, Stay, Stay, Part, Part}, // Fight
        {Stay, Stay, Part, Part, Part}, // Company
        {Stay, Part, Part, Part, Part}, // Story
    };
    for (const auto owner : kAll)
    {
        for (const auto other : kAll)
        {
            CAPTURE(int(owner), int(other));
            const auto outcome = Settle(owner, other);
            REQUIRE(outcome == kExpected[int(owner)][int(other)]);
            // Nobody gets them only to lose them again at once.
            if (outcome == Take)
                REQUIRE(Settle(other, owner) == Stay);
            // A story never loses anybody to another game.
            if (owner == Story)
                REQUIRE(outcome != Take);
        }
    }
}

TEST_CASE("Two players on the same step of a quest share its people")
{
    using Gardner::Errand;
    constexpr uint32_t waits = Errand::Number(0, false), walks = Errand::Number(0, true), other = Errand::Number(7, false);
    static_assert(waits != Errand::kNoTask && walks != Errand::kNoTask && waits != walks && waits != other);
    static_assert(Errand{walks}.OnTheWay() && !Errand{waits}.OnTheWay());
    const auto settle = [](Errand aOwner, Errand aOther) { return Settle(Need::Story, aOwner, Need::Story, aOther); };
    REQUIRE(settle({waits}, {waits}) == Outcome::Stay);
    REQUIRE(settle({walks}, {walks}) == Outcome::Stay);
    // One of the two is further, or it is not clear what they want.
    REQUIRE(settle({waits}, {other}) == Outcome::Part);
    REQUIRE(settle({waits}, {walks}) == Outcome::Part);
    REQUIRE(settle({walks}, {waits}) == Outcome::Part);
    REQUIRE(settle({}, {}) == Outcome::Part);
    REQUIRE(settle({waits}, {}) == Outcome::Part);
    REQUIRE(settle({}, {waits}) == Outcome::Part);
    // This player talks to them or is in a scene with them, and nobody else could do that part.
    REQUIRE(settle({waits}, {waits, true}) == Outcome::Part);
    REQUIRE(settle({waits, true}, {waits, true}) == Outcome::Part);
    // A partner does. The copy just stands by. At the end of a walk this player has to arrive as well.
    REQUIRE(settle({waits, true}, {waits}) == Outcome::Stay);
    REQUIRE(settle({walks, true}, {walks}) == Outcome::Part);

    // For all other reasons nothing changes, whatever a game says about errands.
    for (const auto owner : {Need::None, Need::Grudge, Need::Fight, Need::Company, Need::Story})
        for (const auto wants : {Need::None, Need::Grudge, Need::Fight, Need::Company, Need::Story})
            for (const bool attacked : {false, true})
                if (owner != Need::Story || wants != Need::Story)
                    REQUIRE(Settle(owner, Errand{waits}, wants, Errand{waits}, attacked) == Settle(owner, wants, attacked));
}

TEST_CASE("A step may reach the partner a little later")
{
    using Gardner::Errand;
    constexpr Errand before{Errand::Number(3, false)}, after{Errand::Number(4, false)}, walk{Errand::Number(5, true)};
    REQUIRE(MayCatchUp(after, before, 1000, 1000));
    REQUIRE(MayCatchUp(after, before, 1000, 5999));
    REQUIRE_FALSE(MayCatchUp(after, before, 1000, 6000));
    REQUIRE(MayCatchUp(after, walk, 1000, 1000));
    // Nobody waits who has to act right now.
    REQUIRE_FALSE(MayCatchUp(after, {before.Task, true}, 1000, 1000));
    REQUIRE_FALSE(MayCatchUp({after.Task, true}, walk, 1000, 1000));
    REQUIRE(MayCatchUp({after.Task, true}, before, 1000, 1000));
    REQUIRE_FALSE(MayCatchUp({}, before, 1000, 1000));
    REQUIRE_FALSE(MayCatchUp(after, {}, 1000, 1000));
}

TEST_CASE("Two roles at once are an errand of their own")
{
    using Gardner::Errand;
    std::set<uint32_t> seen;
    for (uint32_t one = 0; one < 300; ++one)
        for (uint32_t two = 0; two < 300; ++two)
        {
            Errand both{Errand::Number(one, one % 3 == 0)};
            both.Join(Errand::Number(two, two % 5 == 0));
            REQUIRE(both.Task != Errand::kNoTask);
            REQUIRE(both.OnTheWay() == (one % 3 == 0 || two % 5 == 0));
            REQUIRE(seen.insert(both.Task).second);
        }
    // One of the two needs an own one.
    Errand mixed{Errand::Number(1, false)};
    mixed.Join(Errand::kNoTask);
    REQUIRE(mixed.Task == Errand::kNoTask);
    mixed.Join(Errand::Number(1, false));
    REQUIRE(mixed.Task == Errand::kNoTask);
}

TEST_CASE("Between two scenes nobody changes places")
{
    using Gardner::Errand;
    constexpr uint32_t waits = Errand::Number(3, false);
    Gardner::Want want;
    want.See(Need::Story, 1000, {waits});
    REQUIRE(want.What == Errand{waits});
    want.See(Need::Story, 2000, {waits, true});
    want.See(Need::Story, 4000, {waits, true});
    REQUIRE(want.What == Errand{waits, true});
    want.See(Need::Story, 13999, {waits});
    REQUIRE(want.What == Errand{waits, true});
    want.See(Need::Story, 14000, {waits});
    REQUIRE(want.What == Errand{waits});
    // The quest has no plan any more. What it was stays with the need, and both go together.
    REQUIRE(want.See(Need::None, 20000) == Need::Story);
    REQUIRE(want.What == Errand{waits});
    REQUIRE(want.See(Need::None, 24000) == Need::None);
    REQUIRE(want.What == Errand{});
    // A talk without any plan, and then a fight
    want.See(Need::Story, 30000, {0, true});
    REQUIRE(want.What == Errand{0, true});
    want.See(Need::Fight, 31000, {waits});
    REQUIRE(want.What == Errand{});
}

TEST_CASE("While a player looks at the map, a partner carries on with the people around")
{
    using enum Need;
    for (const auto partner : {None, Grudge, Fight, Company, Story})
        for (const bool wild : {false, true})
            for (const bool guard : {false, true})
            {
                REQUIRE(CarriesOn(None, partner, wild, guard));
                REQUIRE_FALSE(CarriesOn(Company, partner, wild, guard));
                REQUIRE_FALSE(CarriesOn(Story, partner, wild, guard));
                for (const auto owner : {Grudge, Fight})
                    REQUIRE(CarriesOn(owner, partner, wild, guard) == (!guard && (wild || partner == Grudge || partner == Fight)));
            }
}

TEST_CASE("An enemy is run by the game of whoever it attacks")
{
    using enum Need;
    for (const auto owner : {None, Grudge, Fight, Company, Story})
        for (const auto other : {None, Grudge, Fight, Company, Story})
        {
            const bool fight = (owner == Grudge || owner == Fight) && (other == Grudge || other == Fight);
            REQUIRE(Settle(owner, other, true) == (fight ? Outcome::Take : Settle(owner, other)));
        }
}

TEST_CASE("An enemy who turns from one player to the other does not change hands with every blow")
{
    Aim aim;
    REQUIRE(aim.See(0, 1000) == 0);
    REQUIRE(aim.See(7, 2000) == 7); // the first one at once
    for (uint64_t now = 2500; now != 30000; now += 500)
        REQUIRE(aim.See(now % 5000 < 2500 ? 7 : 9, now) == 7);
    REQUIRE(aim.See(7, 29900) == 7);
    REQUIRE(aim.See(9, 30000) == 7);
    for (uint64_t now = 30500; now != 40000; now += 500)
        REQUIRE(aim.See(9, now) == 7);
    REQUIRE(aim.See(9, 39999) == 7);
    REQUIRE(aim.See(0, 39999) == 7); // out of sight for a moment
    REQUIRE(aim.See(9, 40000) == 9);
    REQUIRE(aim.See(7, 41000) == 9);
    REQUIRE(aim.See(8, 45000) == 9); // the wait is for one of them
    for (uint64_t now = 45500; now != 55000; now += 500)
        REQUIRE(aim.See(8, now) == 9);
    REQUIRE(aim.See(8, 54999) == 9);
    REQUIRE(aim.See(8, 55000) == 8);
    REQUIRE(aim.See(0, 64999) == 8);
    REQUIRE(aim.See(0, 65000) == 0); // the fight is over
    REQUIRE(aim.See(7, 65500) == 7);
    // If the NPC has stopped fighting by itself, two seconds are enough.
    REQUIRE(aim.See(0, 67499, true) == 7);
    REQUIRE(aim.See(0, 67500, true) == 0);
    REQUIRE(aim.See(9, 68000, true) == 9);

    // It has seen the other one twice, and nobody in between. That is no ten seconds of turning away.
    aim = {};
    REQUIRE(aim.See(7, 80000) == 7);
    REQUIRE(aim.See(9, 81000) == 7);
    for (uint64_t now = 81500; now != 90500; now += 500)
        REQUIRE(aim.See(0, now) == 7);
    REQUIRE(aim.See(9, 91000) == 7);
    for (uint64_t now = 91500; now != 101000; now += 500)
        REQUIRE(aim.See(9, now) == 7);
    REQUIRE(aim.See(9, 101000) == 9);
    // Also if nobody looked in between, for example in a loading screen.
    aim = {};
    REQUIRE(aim.See(7, 80000) == 7);
    REQUIRE(aim.See(9, 80500) == 7);
    REQUIRE(aim.See(9, 90500) == 7);
    for (uint64_t now = 91000; now != 100500; now += 500)
        REQUIRE(aim.See(9, now) == 7);
    REQUIRE(aim.See(9, 100500) == 9);
    // Losing sight for a moment does not begin the wait again.
    aim = {};
    REQUIRE(aim.See(7, 102000) == 7);
    for (uint64_t now = 102500; now != 112500; now += 500)
        REQUIRE(aim.See(now % 2000 ? 9 : 0, now) == 7);
    REQUIRE(aim.See(9, 112500) == 9);

    // The fight comes from another game. Here the NPC first has to look around.
    aim.Adopt(100000);
    REQUIRE(aim.See(0, 100500) == Aim::kSomebody);
    REQUIRE(aim.See(7, 101000) == Aim::kSomebody);
    for (uint64_t now = 101500; now != 111000; now += 500)
        REQUIRE(aim.See(7, now) == Aim::kSomebody);
    REQUIRE(aim.See(7, 110999) == Aim::kSomebody);
    REQUIRE(aim.See(7, 111000) == 7);
    aim.Adopt(200000);
    REQUIRE(aim.See(0, 209999, true) == Aim::kSomebody);
    REQUIRE(aim.See(0, 210000) == 0);

    // Under an open map nobody turns away, and no fight ends.
    aim = {};
    REQUIRE(aim.See(7, 300000) == 7);
    REQUIRE(aim.See(9, 301000) == 7);
    REQUIRE(aim.Wait(360000) == 7);
    REQUIRE(aim.See(0, 369999) == 7);
    aim.See(9, 370000);
    for (uint64_t now = 370500; now != 380000; now += 500)
        REQUIRE(aim.See(9, now) == 7);
    REQUIRE(aim.See(9, 379999) == 7);
    REQUIRE(aim.See(9, 380000) == 9);
    aim = {};
    REQUIRE(aim.Wait(390000) == 0);
}

TEST_CASE("Somebody who went their own way comes back without a jump")
{
    using enum Need;
    constexpr float kNear = 500.f * 500.f, kFar = 520.f * 520.f;
    REQUIRE(MayMeet(None, None, kNear));
    REQUIRE(MayMeet(Story, None, kNear));
    REQUIRE_FALSE(MayMeet(None, None, kFar));
    REQUIRE_FALSE(MayMeet(None, Story, kFar));
    REQUIRE_FALSE(MayMeet(Company, Company, kFar));
    REQUIRE_FALSE(MayMeet(None, Grudge, kFar));
    REQUIRE(MayMeet(Company, None, kFar));
    REQUIRE(MayMeet(Fight, Grudge, kFar));
    REQUIRE_FALSE(MayMeet(None, None, std::numeric_limits<float>::quiet_NaN()));
}

TEST_CASE("Somebody alive counts more than a body from another save")
{
    using enum Need;
    // An enemy whom the party would have killed as well falls with the one it has just killed. After an older kill they fight on.
    REQUIRE(OutlastsOf(Grudge, false, true) == Outlasts::OldBody);
    REQUIRE(OutlastsOf(Fight, false, true) == Outlasts::OldBody);
    // The target of a job, a boss with a name and a companion
    for (const Need need : {Grudge, Fight, Company})
        REQUIRE(OutlastsOf(need, false, false) == Outlasts::AnyBody);
    // A friend whom a partner has just killed stays dead for that partner. So does whoever a quest has just let die there.
    REQUIRE(OutlastsOf(None, false, false) == Outlasts::OldBody);
    REQUIRE(OutlastsOf(Story, false, false) == Outlasts::OldBody);
    for (const Need need : {None, Grudge, Fight, Company, Story})
        for (const bool falls : {false, true})
        {
            REQUIRE(OutlastsOf(need, true, falls) == Outlasts::Nobody);
            REQUIRE(OutlastsOf(need, true, falls, true) == Outlasts::Nobody);
            REQUIRE(OutlastsOf(need, false, falls, true) == Outlasts::AnyBody);
        }

    REQUIRE((Replaces(Outlasts::AnyBody, true) && Replaces(Outlasts::AnyBody, false)));
    REQUIRE((!Replaces(Outlasts::OldBody, true) && Replaces(Outlasts::OldBody, false)));
    REQUIRE((!Replaces(Outlasts::FallsToo, true) && Replaces(Outlasts::FallsToo, false)));
    REQUIRE_FALSE((Replaces(Outlasts::Nobody, true) || Replaces(Outlasts::Nobody, false)));
}

TEST_CASE("Whoever comes late finds the enemy of their quest dead as well")
{
    using enum Need;
    for (int i = 0; i != 512; ++i)
    {
        const auto has = [&](int aBit) { return (i >> aBit & 1) != 0; };
        const Bond bond{has(0), has(1), has(2), has(3), has(4), has(5), has(6), has(7), has(8)};
        for (const Need need : {None, Grudge, Company, Story})
            REQUIRE_FALSE(FallsLate(bond, need));
        // Whoever falls late would have fallen beside this player as well, and a quest of theirs is about them.
        if (FallsLate(bond, Fight))
            REQUIRE((!LivesOn(bond) && !bond.Copied && !bond.Essential && !bond.Early && !bond.Choice && !bond.Company && (bond.Wanted || (bond.Enemy && bond.Cast))));
        else
            REQUIRE((LivesOn(bond) || bond.Copied || bond.Company || !(bond.Wanted || (bond.Enemy && bond.Cast))));
    }
    // The dragon at the watchtower, the target of a contract, and a priest in a tomb that no quest asks for
    REQUIRE(FallsLate({.Enemy = true, .Cast = true}, Fight));
    REQUIRE(FallsLate({.Named = true, .Wanted = true}, Fight));
    REQUIRE_FALSE(FallsLate({.Enemy = true, .Named = true}, Fight));
}

TEST_CASE("A need outlasts a short pause")
{
    using enum Need;
    Want want;
    REQUIRE(want.See(None, 50) == None);
    REQUIRE(want.See(Story, 1000) == Story);
    REQUIRE(want.See(None, 10999) == Story);
    REQUIRE(want.See(Story, 11000) == Story);
    REQUIRE(want.See(None, 20999) == Story);
    REQUIRE(want.See(None, 21000) == None);
    // Another reason counts at once.
    REQUIRE(want.See(Story, 30000) == Story);
    REQUIRE(want.See(Fight, 30500) == Fight);
    REQUIRE(want.See(None, 40499) == Fight);
    REQUIRE(want.See(None, 40500) == None);
}

TEST_CASE("An enemy who has fought in a scene stays the party's one until the scene is over")
{
    using enum Need;
    static constexpr uint32_t kScene = 0x5C9DE, kNext = 0x5C9DF;
    // What this save wants of a dragon with a name while its quest plays the scene
    const auto need = [](bool aFights, uint32_t aScene = kScene) { return NeedOf({.Enemy = true, .Named = true, .Cast = true}, {.Busy = aScene != 0, .Fighting = aFights}); };

    // This save's own one lands, talks and then fights. Now the partner's one will do, and that has to last.
    SceneFight fight;
    REQUIRE(need(fight.See(kScene, false, false, false, true, 1000)) == Story);
    REQUIRE(need(fight.See(kScene, true, false, false, true, 1000)) == Fight);
    for (int i = 0; i != 100; ++i)
        REQUIRE(need(fight.See(kScene, false, true, false, true, 1000)) == Fight);
    REQUIRE(need(fight.See(0, false, true, false, true, 1000), 0) == Fight);
    // The next scene is another story, and so is the same one if it begins again.
    REQUIRE(need(fight.See(kNext, false, true, false, true, 1000), kNext) == Story);
    REQUIRE(need(fight.See(kScene, false, true, false, true, 1000)) == Story);

    // One who has never fought here belongs to the scene.
    SceneFight calm;
    REQUIRE(need(calm.See(kScene, false, true, false, true, 1000)) == Story);
    // So does this save's own one as soon as the fight is over.
    REQUIRE(need(calm.See(kScene, true, false, false, true, 1000)) == Fight);
    REQUIRE(need(calm.See(kScene, false, false, false, true, 1000)) == Story);
    REQUIRE(need(calm.See(kScene, false, true, false, true, 1000)) == Story);

    // Somebody with a sword shows when the partner's fight is over.
    SceneFight armed;
    REQUIRE(need(armed.See(kScene, true, false, false, true, 1000)) == Fight);
    REQUIRE(need(armed.See(kScene, false, true, false, true, 1000)) == Fight);
    REQUIRE(need(armed.See(kScene, false, true, true, true, 1000)) == Fight);
    // It may put the sword away for a moment, and be no enemy here as long as it is only a copy.
    for (uint64_t now = 1500; now != 11000; now += 500)
        REQUIRE(need(armed.See(kScene, false, true, false, false, now)) == Fight);
    REQUIRE(need(armed.See(kScene, false, true, false, false, 11000)) == Story);
    REQUIRE(need(armed.See(kScene, false, true, false, false, 11500)) == Story);

    // A friend who fights against somebody else in a scene is not this player's enemy afterwards.
    SceneFight friendly;
    REQUIRE(friendly.See(kScene, true, false, false, false, 1000));
    REQUIRE((!friendly.See(kScene, false, true, false, false, 1500) && !friendly.Scene));

    // A fight without a scene leaves nothing behind.
    SceneFight plain;
    REQUIRE(plain.See(0, true, false, false, true, 1000));
    REQUIRE_FALSE(plain.See(0, false, true, false, true, 1000));
    REQUIRE_FALSE(plain.See(kScene, false, true, false, true, 1000));
}
