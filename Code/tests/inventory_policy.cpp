#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <optional>
#include <limits>
#include <catch2/catch.hpp>
#include <Gardner/InventoryPolicy.h>
#include <Gardner/Pursuit.h>
#include <Gardner/Guard.h>
#include <Gardner/GeneratedLoot.h>
#include <Gardner/RecentDrop.h>
#include <Gardner/Merchants.h>
#include <Gardner/BodyTakes.h>
#include <Gardner/RetiredEncounters.h>
#include <Gardner/DeathLoot.h>
#include <Gardner/OwnDeaths.h>
#include <Gardner/Encounter.h>
#include <Gardner/RetiredTreasure.h>

namespace
{
Inventory::Entry Stack(uint32_t aId, int32_t aCount, bool aWorn = false)
{
    Inventory::Entry result{};
    result.BaseId = GameId(0, aId);
    result.Count = aCount;
    result.ExtraWorn = aWorn;
    return result;
}

Inventory RoundTrip(const Inventory& acSource)
{
    Buffer bytes(40000);
    Buffer::Writer writer(&bytes);
    acSource.Serialize(writer);
    TiltedPhoques::Serialization::WriteVarInt(writer, 913);
    Buffer::Reader reader(&bytes);
    Inventory result;
    result.Entries.push_back(Stack(761, 6));
    result.CurrentMagicEquipment.Shout = GameId(1, 2);
    result.Deserialize(reader);
    REQUIRE(TiltedPhoques::Serialization::ReadVarInt(reader) == 913);
    return result;
}
}

TEST_CASE("Whoever comes back to a body misses only what others have taken", "[inventory][encounter]")
{
    constexpr uint32_t gold = 0xF, pelt = 0x3AD74;
    Gardner::BodyTakes takes;
    Inventory shared;
    const auto missed = [&](const int32_t aHeld, const String& acWho)
    {
        Inventory held;
        held.Entries = {Stack(gold, aHeld), Stack(pelt, 3)};
        const auto result = takes.Missed(held, shared, acWho);
        REQUIRE((result.Entries.empty() || (result.Entries.size() == 1 && result.Entries[0].BaseId == GameId(0, gold))));
        return result.Entries.empty() ? 0 : result.Entries[0].Count;
    };
    REQUIRE(missed(11, "one") == 0);
    takes.Note(Stack(gold, -4), 11, "one");
    takes.Note(Stack(gold, -5), 7, "two");
    // 11, 7 and then 2 coins
    REQUIRE((missed(11, "three") == 9 && missed(7, "three") == 5 && missed(2, "three") == 0));
    // The first player has loaded a save. Their own four coins are in the body again and not in their bag.
    REQUIRE((missed(11, "one") == 5 && missed(7, "one") == 5 && missed(7, "two") == 0 && missed(11, "two") == 4));
    // Never as many as there have been in the shared one, so it is something else
    for (const int32_t other : {1, 3, 8, 12, 18})
        REQUIRE(missed(other, "three") == 0);
    // As long as there are some left, everybody finds just these, also whoever has loaded a save. Nobody takes them twice.
    shared.Entries = {Stack(gold, 2)};
    REQUIRE((missed(11, "one") == 9 && missed(7, "one") == 5 && missed(11, "two") == 9 && missed(11, "three") == 9 && missed(2, "one") == 0));
    // Whatever has filled the shared one again, there is no reason to have less.
    shared.Entries = {Stack(gold, 9)};
    REQUIRE((missed(11, "three") == 2 && missed(7, "three") == 0));
    shared.Entries = {Stack(gold, 11)};
    REQUIRE(missed(11, "three") == 0);
    shared = {};

    SECTION("Something came back into the body")
    {
        takes.Note(Stack(gold, 5), 2, "two");
        REQUIRE((missed(7, "three") == 0 && missed(11, "three") == 4 && missed(2, "three") == 0));
        takes.Note(Stack(gold, -7), 7, "two");
        REQUIRE((missed(7, "three") == 7 && missed(11, "three") == 11 && missed(2, "three") == 2));
    }
    SECTION("Somebody has put the same into their own one")
    {
        for (int i = 0; i != 2 * Gardner::BodyTakes::kMost; ++i)
            takes.Keep(GameId(0, gold), "one"); // told again and again
        for (const bool restarted : {false, true})
        {
            if (restarted)
                takes.Restart(), takes.Note(Stack(gold, -4), 11, "one"), takes.Note(Stack(gold, -5), 7, "two");
            Inventory held;
            held.Entries = {Stack(pelt, 3), Stack(gold, 7)};
            // It is only named, for a game that has started anew.
            const auto own = takes.Missed(held, shared, "one");
            REQUIRE((own.Entries.size() == 1 && own.Entries[0].BaseId == GameId(0, gold) && !own.Entries[0].Count));
            held.Entries.pop_back();
            REQUIRE(takes.Missed(held, shared, "one").Entries.empty());
            REQUIRE((missed(7, "three") == 5 && missed(11, "two") == 4));
        }
        // More than can be remembered. Then nobody loses anything.
        takes.Keep({}, "one");
        for (int i = 1; i != Gardner::BodyTakes::kMost; ++i)
        {
            REQUIRE(missed(7, "three") == 5);
            takes.Keep(GameId(0, 0x1000 + i), "two");
        }
        REQUIRE(missed(7, "three") == 0);
    }
    SECTION("A list that nobody shares, and a very long story")
    {
        Inventory held;
        held.Entries = {Stack(gold, 11)};
        held.LocalOnly = true;
        REQUIRE(takes.Missed(held, shared, "three").Entries.empty());
        for (int i = 0; i != Gardner::BodyTakes::kMost; ++i)
            takes.Note(Stack(pelt, -1), 1000 - i, "two");
        REQUIRE(missed(11, "three") == 0);
    }
    SECTION("It is remembered with the kill, but not for somebody else who stands there")
    {
        const GameId ref{1, 501}, kind{0, 800};
        Inventory left;
        left.Entries = {Stack(gold, 2)};
        for (const bool same : {true, false})
        {
            Gardner::RetiredEncounters retired;
            retired.Record(ref, kind, left, 5., takes);
            Gardner::BodyTakes found;
            REQUIRE(retired.Take(ref, same ? kind : GameId(0, 801), true, 6., &found));
            Inventory held;
            held.Entries = {Stack(gold, 11)};
            REQUIRE(found.Missed(held, left, "three").Entries.size() == (same ? 1 : 0));
        }
    }
}

TEST_CASE("A game knows what its player has left in a body", "[inventory][encounter]")
{
    Gardner::OwnDeposits own;
    constexpr uint32_t sword = 0x12EB7, helmet = 0x12E4D, brewed = 0xFF000ABC;
    own.Move(5, sword, -1); // the enemy's one
    REQUIRE_FALSE(own.Has(5, sword));
    own.Move(5, sword, 2);
    own.Move(5, sword, -1);
    REQUIRE((own.Has(5, sword) && !own.Has(5, helmet) && !own.Has(6, sword)));
    // Their own ones come out first. What is left then belongs to the enemy.
    own.Move(5, sword, -3);
    REQUIRE_FALSE(own.Has(5, sword));
    // A potion that they have brewed stands for nothing else, and what nobody can name is no reason to keep anything.
    own.Move(5, brewed, 1);
    own.Move(5, 0, 1);
    REQUIRE((own.Has(5, brewed) && !own.Has(5, sword) && !own.Has(5, helmet) && !own.Has(5, 0)));
    own.Move(5, brewed, -1);
    REQUIRE_FALSE(own.Has(5, brewed));
}

TEST_CASE("A kill belongs to its spot, whatever the next game has rolled there", "[inventory][encounter]")
{
    const GameId ref{1, 501}, kind{0, 800}, other{0, 801};
    Gardner::RetiredEncounters retired;
    Inventory bag{};
    bag.Entries.push_back(Stack(90, 3));
    retired.Record(ref, kind, bag, 5.);
    REQUIRE_FALSE(retired.Take({2, 501}, kind, true, 6.));
    const auto kept = retired.Take(ref, kind, true, 6.);
    REQUIRE(kept);
    REQUIRE(*kept == bag);
    // The body itself is on the server again.
    REQUIRE_FALSE(retired.Take(ref, kind, true, 6.));

    // Asking whether somebody was killed there leaves the memory as it is, until the game has filled the place again.
    retired.Record(ref, kind, bag, 5.);
    for (int time = 0; time != 2; ++time)
        REQUIRE((retired.Knows(ref, 6.) && retired.Knows(ref, 244.9) && !retired.Knows(ref, 245.) && !retired.Knows({2, 501}, 6.)));
    REQUIRE(retired.Take(ref, kind, true, 6.) == bag);
    REQUIRE_FALSE(retired.Knows(ref, 6.));

    // Another animal lies there just as dead, but it has its own things.
    for (const GameId& found : {other, GameId{}})
    {
        retired.Record(ref, kind, bag, 5.);
        const auto fallen = retired.Take(ref, found, true, 6.);
        REQUIRE(fallen);
        REQUIRE((fallen->LocalOnly && fallen->Entries.empty()));
        retired.Record(ref, found, bag, 5.);
        REQUIRE((found ? retired.Take(ref, found, true, 6.) == bag : retired.Take(ref, found, true, 6.)->LocalOnly));
    }

    // One game that still needs somebody does not bring them back for everybody else.
    retired.Record(ref, kind, bag, 5.);
    REQUIRE_FALSE(retired.Take(ref, other, false, 6.));
    REQUIRE_FALSE(retired.Take(ref, kind, false, 6.));
    REQUIRE(retired.Take(ref, kind, true, 6.) == bag);

    for (const GameId& nobody : {GameId{0xffffffffu, 201}, GameId{0, 0x14}})
    {
        retired.Record(nobody, kind, bag, 5.);
        REQUIRE_FALSE(retired.Take(nobody, kind, true, 6.));
    }
    bag.Entries.front().IsQuestItem = true;
    retired.Record(ref, kind, bag, 5.);
    const auto protectedBag = retired.Take(ref, kind, true, 6.);
    REQUIRE(protectedBag);
    REQUIRE(protectedBag->LocalOnly);
    REQUIRE(protectedBag->Entries.empty());
    bag.Entries.resize(65);
    retired.Record(ref, kind, bag, 5.);
    const auto big = retired.Take(ref, kind, true, 6.);
    REQUIRE(big);
    REQUIRE(big->LocalOnly);
}

TEST_CASE("Nobody stays dead once a place has filled again", "[gardner][encounter]")
{
    const GameId ref{0, 501}, kind{0, 800};
    Gardner::RetiredEncounters retired;
    retired.Record(ref, kind, {}, 100.);
    REQUIRE(retired.Take(ref, kind, true, 339.));
    retired.Record(ref, kind, {}, 100.);
    REQUIRE_FALSE(retired.Take(ref, kind, true, 340.));
    REQUIRE_FALSE(retired.Take(ref, kind, true, 100.));
    // Nor does it matter that the first one to pass by has a game that needs them.
    retired.Record(ref, kind, {}, 100.);
    REQUIRE_FALSE(retired.Take(ref, kind, false, 340.));
    REQUIRE_FALSE(retired.Take(ref, kind, true, 100.));
    // Whoever has seen the body finds somebody alive there.
    retired.Record(ref, kind, {}, 100.);
    retired.Forget(ref);
    REQUIRE_FALSE(retired.Take(ref, kind, true, 101.));

    // Old kills make room for new ones, others don't.
    for (uint32_t i = 1; i <= 1025; ++i)
        retired.Record({0, 0x1000 + i}, kind, {}, 100.);
    REQUIRE(retired.Take({0, 0x1000 + 1024}, kind, true, 101.));
    REQUIRE_FALSE(retired.Take({0, 0x1000 + 1025}, kind, true, 101.));
    retired.Record({0, 0x1000 + 1024}, kind, {}, 100.);
    retired.Record({0, 0x1000 + 1025}, kind, {}, 340.);
    REQUIRE(retired.Take({0, 0x1000 + 1025}, kind, true, 341.));
}

TEST_CASE("Only somebody whom nothing asks for lies dead for a whole party", "[gardner][encounter]")
{
    using namespace Gardner;
    REQUIRE(std::adjacent_find(std::begin(CommonKills), std::end(CommonKills), std::greater_equal<>()) == std::end(CommonKills));
    REQUIRE(*std::prev(std::end(CommonKills)) < 0x05000000);
    // A wolf, some prey and a draugr who are rolled, and a wolf and a skeleton who are not
    for (const uint32_t reference : {0xFA2E2u, 0xEC187u, 0xA811Du, 0x643C5u, 0xA811Fu})
        REQUIRE((CommonKill(reference, false, true) && CommonKill(reference, false, false)));
    // The giant whom a quest sends the player after, and the player
    for (const bool inside : {false, true})
        REQUIRE_FALSE((CommonKill(0x223F7, inside, true) || CommonKill(0x14, inside, true)));
    // Quests look for these by a type in one place: the three at a campfire and a lever, and the bosses of Bleak Falls and Pinewatch.
    for (const uint32_t reference : {0x39FE1u, 0x39FE2u, 0x39FE4u, 0x9BCD6u, 0x2D23Bu})
        REQUIRE_FALSE(CommonKill(reference, true, true));
    // The boss of a place that only a bounty can ask for
    REQUIRE(CommonKill(0x267AC, true, true));
    for (const uint32_t reference : {0x05000D62u, 0xFE001801u})
    {
        REQUIRE(CommonKill(reference, true, true));
        REQUIRE_FALSE((CommonKill(reference, false, true) || CommonKill(reference, true, false)));
    }
}

TEST_CASE("A recent drop belongs to one local reference in one cell and one load", "[inventory]")
{
    Gardner::SessionBoundary session;
    const auto now = Gardner::RecentDrop::Clock::now();
    const Gardner::RecentDrop pending{session.Capture(), now, 123, 0, 789, 1000};
    REQUIRE(pending.Awaiting(session.Capture(), now, 1000));
    REQUIRE(pending.Awaiting(session.Capture(), now + std::chrono::seconds(2), 1000));
    REQUIRE_FALSE(pending.Awaiting(session.Capture(), now + std::chrono::seconds(3), 1000));
    REQUIRE_FALSE(pending.Awaiting(session.Capture(), now, 1001));
    REQUIRE_FALSE(pending.Matches(session.Capture(), now, 123, 0, 789, 1000, 0.f));
    const Gardner::RecentDrop drop{session.Capture(), now, 123, 456, 789, 1000};
    REQUIRE_FALSE(drop.Awaiting(session.Capture(), now, 1000));
    REQUIRE(drop.Matches(session.Capture(), now, 123, 456, 789, 1000, 0.f));
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 124, 456, 789, 1000, 0.f));
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 123, 455, 789, 1000, 0.f));
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 123, 456, 790, 1000, 0.f));
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 123, 456, 789, 1001, 0.f));
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 123, 456, 789, 1000, 2049.f * 2049.f));
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 123, 456, 789, 1000, std::numeric_limits<float>::quiet_NaN()));
    REQUIRE_FALSE(drop.Matches(session.Capture(), now + std::chrono::seconds(121), 123, 456, 789, 1000, 0.f));
    session.SignalLoad();
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 123, 456, 789, 1000, 0.f));
    session.ChangeLink();
    REQUIRE_FALSE(drop.Matches(session.Capture(), now, 123, 456, 789, 1000, 0.f));
    REQUIRE_FALSE(Gardner::RecentDrop{}.Matches(session.Capture(), now, 0, 0, 0, 0, 0.f));
}

TEST_CASE("New ordinary treasure adopts a bounded complete roll without touching worn or personal stacks", "[inventory]")
{
    using namespace Gardner;
    REQUIRE(LootIds::TreasureChest(0x3AC21));
    REQUIRE_FALSE(LootIds::TreasureChest(0x39CF1));
    REQUIRE_FALSE(LootIds::TreasureChest(0x3EF03));
    REQUIRE_FALSE(LootIds::TreasureChest(0x103AC21));
    REQUIRE_FALSE(LootIds::Ordinary(0x14));
    REQUIRE_FALSE(LootIds::Material(0x14));
    REQUIRE(LootIds::Ordinary(0x12EB7));
    REQUIRE(LootIds::Material(0xF));
    REQUIRE(LootIds::Material(0xA));
    Inventory first, second;
    first.Entries = {Stack(0xF, 25), Stack(0x12EB7, 1)};
    second.Entries = {Stack(0xF, 11), Stack(0xA, 3)};
    const auto plan = GeneratedLootPlan(first, second, false);
    REQUIRE(plan);
    REQUIRE(plan->size() == 3);
    REQUIRE(plan->front() == Stack(0xA, 3));
    auto replay = first;
    for (const auto& entry : *plan)
        REQUIRE(replay.AddOrRemoveEntry(entry));
    REQUIRE(MatchingContents(replay, second, false));
    REQUIRE_FALSE(GeneratedLootPlan(replay, second, false));
    REQUIRE(GeneratedLootPlan(first, {}, false));
    REQUIRE_FALSE(GeneratedLootPlan(first, WithheldInventory(), false));
    REQUIRE_FALSE(GeneratedLootPlan(WithheldInventory(), second, true));
    REQUIRE_FALSE(OrdinaryRollDelta(Stack(0xF, -4097)));
    REQUIRE_FALSE(OrdinaryRollDelta(Stack(0xA, 257)));
    REQUIRE_FALSE(OrdinaryRollDelta(Stack(0x14, -1)));
    auto invalid = second;
    invalid.Entries[0].BaseId.ModId = 1;
    REQUIRE_FALSE(GeneratedLootPlan(first, invalid, true));
    invalid = second;
    invalid.Entries[0].IsQuestItem = true;
    REQUIRE_FALSE(GeneratedLootPlan(first, invalid, true));
    invalid = first;
    invalid.Entries[1].ExtraHealth = 1.2f;
    REQUIRE_FALSE(GeneratedLootPlan(invalid, second, true));
    first.Entries[1].ExtraWorn = true;
    REQUIRE_FALSE(GeneratedLootPlan(first, second, true));
    second.Entries.push_back(first.Entries[1]);
    REQUIRE(GeneratedLootPlan(first, second, true));
    REQUIRE_FALSE(GeneratedLootPlan(first, second, false));
    REQUIRE(first.Entries[0].Count == 25);
    REQUIRE(first.Entries[1].ExtraWorn);

    // Another weapon in one game costs nobody the same purse.
    Inventory own, owner;
    own.Entries = {Stack(0xF, 25), Stack(0x12EB7, 1), Stack(0x3EADE, 2), Stack(0x14, 1)};
    own.Entries[1].ExtraWorn = true;
    owner.Entries = {Stack(0xF, 11), Stack(0xA, 3), Stack(0x12EB7, 2)};
    REQUIRE(SpoilsPlan(own, owner) == Vector<Inventory::Entry>{Stack(0xF, -14), Stack(0xA, 3), Stack(0x3EADE, -2)});
    REQUIRE(SpoilsPlan(owner, owner).empty());
    own.Partial = true; // the lockpicks could be in there under another name
    REQUIRE(SpoilsPlan(own, owner) == Vector<Inventory::Entry>{Stack(0xF, -14), Stack(0x3EADE, -2)});
    owner.Partial = true;
    REQUIRE(SpoilsPlan(own, owner) == Vector<Inventory::Entry>{Stack(0xF, -14)});
    REQUIRE(SpoilsPlan(own, WithheldInventory()).empty());
    REQUIRE(SpoilsPlan(WithheldInventory(), owner).empty());
}

TEST_CASE("An absent inventory is distinct from an empty one on the wire", "[inventory]")
{
    Inventory personal;
    personal.Entries = {Stack(15, 3291), Stack(666, 1, true), Stack(666, 2), Stack(512, 7, true)};
    personal.Entries[1].IsQuestItem = true;
    personal.Entries.back().ExtraCharge = 55;
    personal.CurrentMagicEquipment.LeftHandSpell = GameId(0, 870);
    const auto withheld = Gardner::WithheldInventory();
    REQUIRE(RoundTrip(personal) == withheld);
    REQUIRE(RoundTrip(withheld) == withheld);
    REQUIRE(RoundTrip({}) == Inventory{});
    REQUIRE(withheld != Inventory{});
    REQUIRE(Gardner::ForInventoryPeer(personal, false) == withheld);
    const auto visible = Gardner::ForInventoryPeer(personal, true);
    REQUIRE(visible.Entries.size() == 1);
    REQUIRE(visible.Entries.front() == Stack(512, 1, true));
    REQUIRE(visible.CurrentMagicEquipment == personal.CurrentMagicEquipment);
    REQUIRE(RoundTrip(visible) == visible);
    REQUIRE(Gardner::ForInventoryPeer(visible, true) == visible);
    REQUIRE(personal.Entries[0].Count == 3291);
    REQUIRE(personal.Entries[1].IsQuestItem);
    REQUIRE(personal.Entries.back().ExtraCharge == 55);
    // A renamed or improved cuirass is seen as the plain one. Its details stay on this PC, a quest piece stays hidden.
    Inventory named;
    named.Entries = {Stack(812, 1, true), Stack(813, 1, true), Stack(814, 1)};
    for (auto& entry : named.Entries)
        entry.LocalOnly = true;
    named.Entries[0].ExtraHealth = 1.3f;
    named.Entries[1].IsQuestItem = true;
    const auto worn = Gardner::ForInventoryPeer(named, true);
    REQUIRE(worn.Entries.size() == 1);
    REQUIRE(worn.Entries.front() == Stack(812, 1, true));
    REQUIRE(RoundTrip(worn) == worn);
    REQUIRE(Gardner::ForInventoryPeer(named, false) == withheld);
    personal.LocalOnly = true;
    REQUIRE(Gardner::ForInventoryPeer(personal, true) == withheld);
    Inventory malformed;
    malformed.Entries.push_back(Stack(15, 100, true));
    REQUIRE(Gardner::DisplayEquipment(malformed).Entries.empty());
    malformed.Entries.front().LocalOnly = true;
    REQUIRE(RoundTrip(malformed) == withheld);
    Inventory full;
    for (uint32_t i = 1; i <= Gardner::kInventoryLimit; ++i)
        full.Entries.push_back(Stack(i, 1));
    REQUIRE(RoundTrip(full) == full);
    REQUIRE_FALSE(full.AddOrRemoveEntry(Stack(8301, 1)));
    full.Entries.push_back(Stack(8301, 1));
    REQUIRE(RoundTrip(full) == withheld);
}

TEST_CASE("Outfit repair only requests unambiguous armor already present", "[inventory]")
{
    const auto desired = Stack(812, 1, true);
    Inventory held{};
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, desired));
    held.Entries.push_back(Stack(812, 1));
    REQUIRE(Gardner::CanWearHeldPiece(held, desired));
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, Stack(812, 1)));
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, Stack(812, 2, true)));
    auto unrelated = Stack(819, 1);
    unrelated.IsQuestItem = true;
    held.Entries.push_back(unrelated);
    REQUIRE(Gardner::CanWearHeldPiece(held, desired));
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, Stack(819, 1, true)));
    held.Entries[0].ExtraWorn = true;
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, desired));
    held.Entries[0].ExtraWorn = false;
    held.Entries[0].ExtraHealth = 1.25f;
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, desired));
    held.Entries[0].ExtraHealth = 0.f;
    held.LocalOnly = true;
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, desired));
    held.LocalOnly = false;
    held.Entries.push_back(Stack(812, 1));
    REQUIRE_FALSE(Gardner::CanWearHeldPiece(held, desired));
}

TEST_CASE("A debit cannot consume other variants or a protected inventory", "[inventory]")
{
    Inventory inv;
    REQUIRE_FALSE(inv.AddOrRemoveEntry(Stack(876, -1)));
    REQUIRE(inv.AddOrRemoveEntry(Stack(876, 8)));
    const Inventory original = inv;
    for (int32_t n : {0, -9, std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max(), Gardner::kStackLimit})
    {
        REQUIRE_FALSE(inv.AddOrRemoveEntry(Stack(876, n)));
        REQUIRE(inv == original);
    }
    REQUIRE_FALSE(inv.AddOrRemoveEntry(Stack(876, -1, true)));
    REQUIRE_FALSE(inv.AddOrRemoveEntry(Stack(0, 1)));
    auto protectedCopy = Stack(876, -2);
    protectedCopy.IsQuestItem = true;
    REQUIRE_FALSE(inv.AddOrRemoveEntry(protectedCopy));
    protectedCopy.Count = 1;
    inv.Entries.push_back(protectedCopy);
    REQUIRE_FALSE(inv.AddOrRemoveEntry(Stack(876, -1)));
    REQUIRE_FALSE(Gardner::InventoryPlan(inv, original, true));
    REQUIRE_FALSE(Gardner::InventoryPlan(original, inv, true));
    inv = original;
    auto specialized = Stack(876, -1);
    specialized.EnchantData.IsWeapon = true;
    REQUIRE_FALSE(inv.AddOrRemoveEntry(specialized));
    auto other = specialized;
    other.EnchantData.Effects.emplace_back().Magnitude = 4;
    REQUIRE_FALSE(other.CanBeMerged(specialized));
    REQUIRE_FALSE(inv.AddOrRemoveEntry(other));
    REQUIRE(inv == original);
    REQUIRE(inv.AddOrRemoveEntry(Stack(876, -5)));
    REQUIRE(inv.Entries.front().Count == 3);
    REQUIRE(inv.AddOrRemoveEntry(Stack(876, -3)));
    REQUIRE(inv.Entries.empty());
}

TEST_CASE("Reconciliation changes only ordinary mismatched stacks and validates before writing", "[inventory]")
{
    Inventory before, after;
    before.Entries = {Stack(11, 1), Stack(12, 2), Stack(13, 9), Stack(14, 3)};
    after.Entries = {Stack(11, 1), Stack(12, 2, true), Stack(13, 2), Stack(98, 1)};
    const auto plan = Gardner::InventoryPlan(before, after, true);
    REQUIRE(plan);
    REQUIRE(plan->size() == 5);
    Inventory simulated = before;
    for (const auto& entry : *plan)
    {
        REQUIRE(entry.BaseId != GameId(0, 11));
        REQUIRE(simulated.AddOrRemoveEntry(entry));
    }
    const auto replay = Gardner::InventoryPlan(simulated, after, true);
    REQUIRE(replay);
    REQUIRE(replay->empty());
    REQUIRE_FALSE(Gardner::InventoryPlan(before, after, false));
    REQUIRE_FALSE(Gardner::InventoryPlan(before, Gardner::WithheldInventory(), true));
    REQUIRE_FALSE(Gardner::InventoryPlan(Gardner::WithheldInventory(), after, true));
    auto missing = after;
    missing.Entries.back().BaseId.ModId = 0xffffffff;
    REQUIRE_FALSE(Gardner::InventoryPlan(before, missing, true));
    auto duplicate = after;
    duplicate.Entries.push_back(Stack(11, 5));
    REQUIRE_FALSE(Gardner::InventoryPlan(before, duplicate, true));
    auto badCharge = after;
    badCharge.Entries.back().ExtraCharge = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(Gardner::InventoryPlan(before, badCharge, true));
    auto badSpell = after;
    badSpell.CurrentMagicEquipment.Shout = GameId(0xffffffff, 1);
    REQUIRE_FALSE(Gardner::InventoryPlan(before, badSpell, true));
    REQUIRE(after != badSpell);
}

TEST_CASE("Each loot change requires an exact preceding quantity", "[inventory]")
{
    Inventory bag;
    bag.Entries.push_back(Stack(312, 3));
    const auto removal = Stack(312, -2);
    REQUIRE(Gardner::CanChangeStack(bag, removal, 3, false));
    REQUIRE_FALSE(Gardner::CanChangeStack(bag, removal, 1, false));
    REQUIRE(bag.AddOrRemoveEntry(removal));
    REQUIRE_FALSE(Gardner::CanChangeStack(bag, removal, 3, false));
    REQUIRE_FALSE(Gardner::CanChangeStack(bag, removal, 1, false));
    REQUIRE_FALSE(Gardner::CanChangeStack(bag, Stack(312, -1, true), 1, true));
    REQUIRE(Gardner::CanChangeStack(bag, Stack(413, 5), 0, false));
    REQUIRE_FALSE(Gardner::CanChangeStack(bag, Stack(413, 5, true), 0, false));
    REQUIRE_FALSE(Gardner::CanChangeStack(bag, Stack(413, -1), 0, false));
    REQUIRE_FALSE(Gardner::CanChangeStack(bag, Stack(312, Gardner::kStackLimit), 1, false));
    Inventory alternate = bag;
    alternate.Entries.push_back(Stack(414, 8));
    REQUIRE_FALSE(Gardner::MatchingContents(bag, alternate, false));
    bag.Entries.insert(bag.Entries.begin(), Stack(414, 8));
    REQUIRE(Gardner::MatchingContents(bag, alternate, false));
    alternate.LocalOnly = true;
    REQUIRE_FALSE(Gardner::MatchingContents(bag, alternate, false));
    REQUIRE_FALSE(Gardner::FlushObjectBatch(0, 0, 512));
    REQUIRE(Gardner::FlushObjectBatch(24, 0, 0));
    REQUIRE_FALSE(Gardner::FlushObjectBatch(23, 256, 512));
    REQUIRE(Gardner::FlushObjectBatch(1, 257, 512));
}

TEST_CASE("The list of somebody who is still loading follows the server", "[gardner][inventory]")
{
    Inventory list;
    list.Entries = {Stack(10, 18), Stack(11, 1), Stack(12, 3)};
    // The quiver was put on since the list came, and so was the armor.
    Gardner::FollowServer(list, Stack(10, -1, true), 18);
    Gardner::FollowServer(list, Stack(11, -1, true), 1);
    Gardner::FollowServer(list, Stack(13, 2), 0);
    Inventory after;
    after.Entries = {Stack(12, 3), Stack(10, 17, true), Stack(13, 2)};
    REQUIRE(list == after);
    // The server knows the number better than this list.
    Gardner::FollowServer(list, Stack(12, -1), 9);
    GameId id(0, 12);
    REQUIRE(list.GetEntryCountById(id) == 8);

    auto special = Stack(12, -1);
    special.ExtraHealth = 1.2f;
    const auto before = list;
    Gardner::FollowServer(list, special, 8);
    Gardner::FollowServer(list, Stack(12, Gardner::kStackLimit), 8);
    REQUIRE(list == before);
    auto none = Gardner::WithheldInventory();
    Gardner::FollowServer(none, Stack(12, 1), 0);
    REQUIRE(none == Gardner::WithheldInventory());
}

TEST_CASE("A mixed inventory shares only unambiguous stacks and uses the actual corpse outfit", "[gardner]")
{
    using namespace Gardner;
    Inventory loot;
    auto special = Stack(12, 1);
    special.ExtraHealth = 1.2f;
    loot.Entries = {Stack(0xF, 18), special, Stack(12, 1), Stack(0x3619E, 1, true)};
    const auto common = CommonStacks(loot);
    REQUIRE(ShareableInventory(common));
    REQUIRE(common.Partial);
    REQUIRE(RoundTrip(common) == common);
    REQUIRE_FALSE(GeneratedLootPlan(common, {}, true));
    REQUIRE_FALSE(InventoryPlan({}, common, true));
    REQUIRE(common.Entries.size() == 2);
    REQUIRE(CommonStacks(loot, false).Entries.size() == 1);
    REQUIRE_FALSE(UnambiguousStack(loot, GameId(0, 12)));
    REQUIRE(UnambiguousStack(loot, GameId(0, 0xF)));
    REQUIRE(UnambiguousStack(loot, GameId(0, 13)));
    const auto delta = Stack(0x3619E, -1);
    REQUIRE_FALSE(CorpseRemoval(common, delta, false).IsWorn());
    const auto worn = CorpseRemoval(common, delta, true);
    REQUIRE(worn.IsWorn());
    REQUIRE(CanChangeStack(common, worn, 1, true));
    REQUIRE_FALSE(CanChangeStack(common, worn, 2, true));
    auto bare = common;
    bare.Entries.back().ExtraWorn = false;
    REQUIRE_FALSE(CorpseRemoval(bare, worn, true).IsWorn());
    auto poison = delta;
    poison.ExtraPoisonId = GameId(0, 5);
    REQUIRE(CorpseRemoval(common, poison, true) == poison);
    REQUIRE(Pieces({}) == 0);
    // All arrows of a dead archer, or some of them, although they are still in its quiver
    Inventory quiver;
    quiver.Entries = {Stack(0x1397D, 18, true), Stack(0xF, 3)};
    for (const int32_t count : {-18, -5, -1})
    {
        const auto arrows = CorpseRemoval(quiver, Stack(0x1397D, count), true);
        REQUIRE(arrows == Stack(0x1397D, count, true));
        REQUIRE(CanChangeStack(quiver, arrows, 18, true));
        REQUIRE_FALSE(CorpseRemoval(quiver, Stack(0x1397D, count), false).IsWorn()); // The living keep theirs.
    }
    REQUIRE_FALSE(CorpseRemoval(quiver, Stack(0x1397D, -19), true).IsWorn());
    REQUIRE_FALSE(CorpseRemoval(quiver, Stack(0x1397D, 2), true).IsWorn());
    REQUIRE(Pieces(quiver) == 21);
    // Something for a quest stays with whoever carries it, like every special thing. It never hides the rest of a body, but a whole
    // container that belongs to a quest.
    const auto gold = GameId(0, 0xF);
    for (auto& entry : loot.Entries)
        entry.IsQuestItem = entry.BaseId == gold;
    REQUIRE_FALSE(CommonStacks(loot).LocalOnly);
    REQUIRE(CommonStacks(loot).Partial);
    auto armor = delta.BaseId;
    REQUIRE(CommonStacks(loot).GetEntryCountById(armor) == 1);
    REQUIRE(ForInventoryPeer(CommonStacks(loot), false) == CommonStacks(loot));
    REQUIRE(UnambiguousStack(loot, delta.BaseId, true));
    REQUIRE_FALSE(UnambiguousStack(loot, gold, true));
    REQUIRE(CorpseRemoval(loot, delta, true).IsWorn());
    for (const auto& entry : CommonStacks(loot).Entries)
        REQUIRE((entry.BaseId != gold && !entry.IsQuestItem));
    REQUIRE(CommonStacks(loot, false).LocalOnly);
    REQUIRE_FALSE(UnambiguousStack(loot, delta.BaseId));
    REQUIRE(CommonStacks(WithheldInventory()).LocalOnly);
}

TEST_CASE("A confirmed hit can redirect attention without ping pong", "[gardner]")
{
    Gardner::Pursuit fight{};
    fight.Hit(1, 1000);
    REQUIRE_FALSE(fight.PreferStriker(1000, 360.f, 380.f, false));
    fight.Hit(1, 1800);
    REQUIRE(fight.PreferStriker(1900, 320.f, 380.f, false));
    REQUIRE_FALSE(fight.Fresh(1900));
    fight.Hit(2, 2000);
    fight.Hit(2, 2050);
    REQUIRE_FALSE(fight.PreferStriker(2100, 12.f, 640.f, false));
    REQUIRE_FALSE(fight.PreferStriker(5900, 12.f, 640.f, false));
    fight.Hit(2, 6000);
    REQUIRE_FALSE(fight.PreferStriker(6001, 5000.f, 50.f, true));
    REQUIRE(fight.PreferStriker(6010, 88.f, 730.f, false));
    fight.Hit(1, 6400);
    REQUIRE(fight.PreferStriker(6500, 900.f, 0.f, true));
}

TEST_CASE("A giant abandons a long unanswered chase but stays in a real fight", "[gardner]")
{
    Gardner::Pursuit chase{};
    REQUIRE_FALSE(chase.AbandonChase(500, -23000.f, 0.f, true));
    REQUIRE_FALSE(chase.AbandonChase(14000, -13000.f, 0.f, true));
    REQUIRE_FALSE(chase.AbandonChase(18000, -21000.f, 0.f, true));
    chase.Hit(2, 18001);
    REQUIRE_FALSE(chase.AbandonChase(22000, -10000.f, 0.f, true));
    REQUIRE(chase.AbandonChase(31000, -8000.f, 0.f, true));
    REQUIRE_FALSE(chase.AbandonChase(31500, -7800.f, 0.f, false));
    REQUIRE(chase.AbandonChase(32000, -7800.f, 0.f, true));
    chase.Hit(1, 32100);
    REQUIRE_FALSE(chase.AbandonChase(32500, -7800.f, 0.f, true));
    REQUIRE_FALSE(chase.AbandonChase(33500, NAN, 0.f, true));
    REQUIRE_FALSE(chase.AbandonChase(59000, 22000.f, 0.f, true));
}

TEST_CASE("Fresh kills only add missing ordinary death items once", "[gardner][inventory]")
{
    using namespace Gardner;
    Inventory before, after;
    before.Entries = {Stack(0xF, 4), Stack(0x3619E, 1, true)};
    after.Entries = {Stack(0xF, 7), Stack(0x3AD74, 1), Stack(0x3619E, 1), Stack(0x12EB7, 1, true)};
    auto changes = FreshDeathItems(before, after);
    REQUIRE(changes.Entries.size() == 1);
    REQUIRE(changes.Entries.front().BaseId.BaseId == 0x3AD74);
    REQUIRE(before.AddOrRemoveEntry(changes.Entries.front()));
    REQUIRE(FreshDeathItems(before, after).Entries.empty());
    REQUIRE(FreshDeathItems({}, WithheldInventory()).Entries.empty());
    REQUIRE(FreshDeathItems(WithheldInventory(), after).Entries.empty());
    after.Partial = true;
    REQUIRE(FreshDeathItems({}, after).Entries.empty());
    after.Partial = false;
    after.Entries = {Stack(0x3AD6D, 1)};
    REQUIRE(FreshDeathItems({}, after).Entries.size() == 1);
    after.Entries.front().IsQuestItem = true;
    REQUIRE(FreshDeathItems({}, after).Entries.empty());
}

TEST_CASE("Menu close fills missed plain takes without echo or deposits", "[gardner][inventory]")
{
    using namespace Gardner;
    Inventory prior, after;
    prior.Entries = {Stack(0xF, 35), Stack(0x3619E, 1, true), Stack(0x3AD74, 1)};
    after.Entries = {Stack(0xF, 18), Stack(0xA, 2)};
    std::unordered_set<GameId> observed{GameId(0, 0x3AD74)};
    auto plan = MissedTakes(prior, after, observed, true);
    REQUIRE(plan.size() == 2);
    REQUIRE(plan[0].Count == -17);
    REQUIRE(plan[1].IsWorn());
    REQUIRE(plan[1].Count == -1);
    REQUIRE(MissedTakes(prior, after, {}, false).empty());
    prior.Entries.erase(prior.Entries.begin() + 1);
    REQUIRE(MissedTakes(prior, after, observed, false).size() == 1);
    REQUIRE(MissedTakes(prior, {}, {}, false).size() == 2);
    after.Entries.front().ExtraCharge = 50.f;
    REQUIRE(MissedTakes(prior, after, observed, false).empty());
    after.Entries.front().IsQuestItem = true;
    REQUIRE(MissedTakes(prior, after, {}, false).empty());
    REQUIRE(MissedTakes(prior, WithheldInventory(), {}, false).empty());

    // Two are gone. This player has them only if exactly two have come into the bag.
    const auto gone = Stack(761, -2);
    for (int32_t now = 0; now != 8; ++now)
        REQUIRE(CameIntoBag({{gone.BaseId, 3}}, now, gone) == (now == 5));
    REQUIRE_FALSE(CameIntoBag({}, 2, gone));
    REQUIRE_FALSE(CameIntoBag({{gone.BaseId, 3}}, std::nullopt, gone));
}

TEST_CASE("One unusual avatar item cannot block unrelated armor, ammunition or a bound hand", "[inventory][gardner]")
{
    using namespace Gardner;
    Inventory held, target;
    auto custom = Stack(90, 1, true);
    custom.ExtraHealth = 1.2f;
    auto quest = Stack(91, 1, true);
    quest.IsQuestItem = true;
    held.Entries = {custom, quest, Stack(42, 1), Stack(43, 1, true), Stack(44, 1), Stack(44, 1),
                    Stack(45, 3), Stack(46, 1, true), Stack(47, 1, true)};
    auto left = Stack(47, 1);
    left.ExtraWornLeft = true;
    target.Entries = {Stack(42, 1, true), Stack(44, 1, true), Stack(45, 1, true), Stack(46, 1, true),
                      left, Stack(0x3619E, 1, true), Stack(48, 1, true), Stack(90, 1, true)};
    const auto plan = AvatarPlan(held, target);
    REQUIRE(plan);
    REQUIRE(plan->Remove.size() == 1);
    REQUIRE(plan->Remove.front() == Stack(43, -1, true));
    REQUIRE(plan->Add.size() == 2);
    REQUIRE(plan->Add[0] == Stack(0x3619E, 1, true));
    REQUIRE(plan->Add[1] == Stack(48, 1, true));
    REQUIRE(plan->Equip.size() == 2);
    REQUIRE(plan->Equip[0] == Stack(42, 1, true));
    REQUIRE(plan->Equip[1] == left);
    const auto settled = AvatarPlan(target, target);
    REQUIRE(settled);
    REQUIRE(settled->Remove.empty());
    REQUIRE(settled->Add.empty());
    REQUIRE(settled->Equip.empty());
    REQUIRE_FALSE(AvatarPlan(WithheldInventory(), target));
    REQUIRE_FALSE(AvatarPlan(held, WithheldInventory()));
    REQUIRE_FALSE(AvatarPlan(target, held));
    target.Entries.push_back(Stack(0xF, 1, true));
    REQUIRE_FALSE(AvatarPlan(held, target));
    target.Entries.back() = Stack(66, 1);
    REQUIRE_FALSE(AvatarPlan(held, target));
    target.Entries.back() = Stack(66, 32, true);
    REQUIRE_FALSE(AvatarPlan(held, target));
}

TEST_CASE("A travel record only remembers common loot for an exact depleted dungeon chest", "[inventory][gardner]")
{
    using namespace Gardner;
    const GameId ref(0, 0xE5FB5), cell(0, 700), world(0, 80);
    constexpr uint32_t base = 0x3AC21;
    RetiredTreasure history;
    Inventory roll;
    roll.Entries = {Stack(0xF, 10), Stack(0xA, 2)};
    Inventory remaining;
    remaining.Entries = {Stack(0xF, 3)};
    REQUIRE(RetiredTreasure::Eligible(ref, cell, base, roll));
    REQUIRE_FALSE(RetiredTreasure::Eligible(GameId(0, 0x39CF1), cell, base, roll));
    REQUIRE_FALSE(RetiredTreasure::Eligible(GameId(0, 0x3EF03), cell, base, roll));
    REQUIRE_FALSE(RetiredTreasure::Eligible(GameId(2, 0xE5FB5), cell, base, roll));
    REQUIRE_FALSE(RetiredTreasure::Eligible(ref, cell, 0x14, roll));
    REQUIRE_FALSE(RetiredTreasure::Eligible(ref, cell, base, WithheldInventory()));
    history.Record(ref, cell, world, base, remaining);
    REQUIRE_FALSE(history.Take(ref, cell, {}, base, roll));
    REQUIRE_FALSE(history.Take(ref, {0, 701}, world, base, roll));
    REQUIRE(history.Take(ref, cell, world, base, roll) == remaining);
    REQUIRE_FALSE(history.Take(ref, cell, world, base, roll));
    history.Record(ref, cell, world, base, {});
    REQUIRE(history.Take(ref, cell, world, base, roll) == Inventory{});
    // The looter's own chest offers no roll. The record survives for the next player, once.
    history.Record(ref, cell, world, base, remaining);
    REQUIRE_FALSE(history.Resume(ref, {0, 701}, world));
    REQUIRE_FALSE(history.Resume(ref, cell, {}));
    REQUIRE_FALSE(history.Resume({0, 0xE5FB6}, cell, world));
    const auto kept = history.Resume(ref, cell, world);
    REQUIRE(kept);
    REQUIRE(kept->first == base);
    REQUIRE(kept->second == remaining);
    REQUIRE_FALSE(history.Resume(ref, cell, world));
    REQUIRE_FALSE(history.Take(ref, cell, world, base, roll));
    history.Record(ref, cell, world, base, remaining);
    REQUIRE_FALSE(history.Take(ref, cell, world, base, WithheldInventory()));
    REQUIRE_FALSE(history.Take(ref, cell, world, base, roll));
    auto custom = roll;
    custom.Entries.front().ExtraCharge = 1.f;
    REQUIRE_FALSE(RetiredTreasure::Eligible(ref, cell, base, custom));
    custom = roll;
    custom.Partial = true;
    REQUIRE_FALSE(RetiredTreasure::Eligible(ref, cell, base, custom));
    custom = roll;
    custom.Entries.back().IsQuestItem = true;
    REQUIRE_FALSE(RetiredTreasure::Eligible(ref, cell, base, custom));
    custom = roll;
    custom.Entries.front().Count = 1000000;
    REQUIRE_FALSE(RetiredTreasure::Eligible(ref, cell, base, custom));
}

TEST_CASE("A death receipt confirms an exact early addition but never refills a fresh withdrawal", "[gardner][inventory]")
{
    using namespace Gardner;
    DeathLoot receipt;
    const auto pelt = Stack(0x3AD74, 1);
    Inventory bag, report;
    report.Entries.push_back(pelt);
    REQUIRE(bag.AddOrRemoveEntry(pelt));
    receipt.Observe(pelt, 0, 4, 100, true);
    REQUIRE(receipt.Confirm(bag, report, 4, 200) == report);
    REQUIRE(bag == report);
    REQUIRE(receipt.Confirm(bag, report, 4, 200).Entries.empty());
    receipt.Observe(pelt, 0, 4, 100, false);
    REQUIRE(receipt.Confirm(bag, report, 4, 200).Entries.empty());
    receipt.Observe(pelt, 0, 4, 100, true);
    REQUIRE(receipt.Confirm(bag, report, 5, 200).Entries.empty());
    receipt.Observe(pelt, 0, 4, 100, true);
    REQUIRE(receipt.Confirm(bag, report, 4, 2601).Entries.empty());
    receipt.Observe(pelt, 0, 4, 100, true);
    receipt.Observe(Stack(0x3AD74, -1), 1, 4, 200, false);
    REQUIRE(bag.AddOrRemoveEntry(Stack(0x3AD74, -1)));
    REQUIRE(receipt.Confirm(bag, report, 4, 300).Entries.empty());
    REQUIRE(bag.Entries.empty());
    REQUIRE(receipt.Confirm(bag, report, 4, 400) == report);
    REQUIRE(bag == report);
    REQUIRE(FreshDeathItems(bag, report).Entries.empty());
    REQUIRE(FreshDeathItems({}, report) == report);
}

TEST_CASE("What only comes with a death is told also of a body with something special in it", "[gardner][inventory]")
{
    using namespace Gardner;
    // Bones, scales and the pelts that lie in no chest
    for (const uint32_t id : {0x3AD57u, 0x3ADA3u, 0x3ADA4u, 0xD284Du, 0xD4B35u, 0xD4BE7u})
        REQUIRE(OrdinaryRollDelta(Stack(id, 1)));
    // The claw and the journal of Bleak Falls Barrow and two keys of the Thieves Guild. Every quest hands out its own.
    for (const uint32_t id : {0x39647u, 0x39654u, 0x2BAA7u, 0x5CDC6u})
        REQUIRE_FALSE(OrdinaryRollDelta(Stack(id, 1)));

    auto mask = Stack(0x61CB9, 1, true), staff = Stack(0x29B73, 1), purse = Stack(0xF, 150);
    staff.ExtraCharge = 100.f;
    Inventory before, after, partners;
    before.Entries = {mask, staff, Stack(0x3EADE, 2)};
    after.Entries = {mask, staff, Stack(0x3EADE, 3), purse, Stack(0x3ADA4, 1), Stack(0x29B73, 1), Stack(0x5E617, 1)};
    // More of something that was there already can't be told apart. Neither can a second staff. A book is nobody else's business.
    auto more = AbsentStacks(before, after);
    REQUIRE(more.Entries.size() == 2);
    REQUIRE(more.Entries[0] == purse);
    REQUIRE(more.Entries[1] == Stack(0x3ADA4, 1));
    REQUIRE(AbsentStacks(after, after).Entries.empty());
    REQUIRE(AbsentStacks(WithheldInventory(), after).Entries.empty());
    REQUIRE(AbsentStacks(before, WithheldInventory()).Entries.empty());

    // The list on the server leaves the mask and the staff out.
    Inventory held;
    held.Partial = true;
    DeathLoot death;
    REQUIRE(death.Confirm(held, more, 4, 200) == more);
    REQUIRE(held.Entries.size() == 2);
    REQUIRE(death.Confirm(held, more, 4, 300).Entries.empty()); // never twice
    partners.Entries = {mask, Stack(0xF, 3)};
    more = AbsentStacks(partners, more);
    REQUIRE(more.Entries.size() == 1);
    REQUIRE(more.Entries.front().BaseId.BaseId == 0x3ADA4);
    for (uint32_t i = 0; i != 17; ++i)
        after.Entries.push_back(Stack(0x12E49 + i, 1));
    REQUIRE(AbsentStacks({}, after).Entries.size() <= 16);
}

TEST_CASE("What a death has brought is kept until it is told", "[gardner][inventory]")
{
    using namespace Gardner;
    OwnDeaths deaths;
    Inventory bones, purse;
    bones.Entries = {Stack(0x3ADA4, 1)};
    purse.Entries = {Stack(0xF, 150)};
    deaths.Note(0x5A6CA, bones);
    deaths.Note(0xF8A48, purse);
    REQUIRE(deaths.Of(0x5A6CA) == bones);
    REQUIRE(deaths.Of(0x5A6CA) == bones); // The message can fail, and the next update tells it again.
    REQUIRE(deaths.Of(0xF8A48) == purse);
    REQUIRE(deaths.Of(0x3530D).Entries.empty());
    deaths.Note(0x5A6CA, {}); // raised and fallen once more, with nothing new
    REQUIRE(deaths.Of(0x5A6CA).Entries.empty());
    for (uint32_t i = 1; i != 200; ++i)
        deaths.Note(i, purse);
    REQUIRE(deaths.Of(0xF8A48).Entries.empty());
    REQUIRE(deaths.Of(199) == purse);
    g_boundary.SignalLoad(); // Another save has other bodies.
    REQUIRE(deaths.Of(199).Entries.empty());
}

TEST_CASE("A chest that a merchant sells from is known", "[gardner][inventory]")
{
    using namespace Gardner;
    REQUIRE(std::adjacent_find(std::begin(MerchantChests), std::end(MerchantChests), std::greater_equal<>()) == std::end(MerchantChests));
    REQUIRE(MerchantChest(0xABB42)); // of a court wizard
    for (const uint32_t reference : {0u, 0xABB40u, 0xABB43u, 0x050ABB42u})
        REQUIRE_FALSE(MerchantChest(reference));
}

TEST_CASE("Storage that the game never refills is no treasure", "[gardner][inventory]")
{
    using namespace Gardner;
    REQUIRE(std::adjacent_find(std::begin(Keepers), std::end(Keepers), std::greater_equal<>()) == std::end(Keepers));
    REQUIRE(std::none_of(std::begin(Keepers), std::end(Keepers), LootIds::TreasureChest));
    REQUIRE(std::end(Keepers)[-1] < 0x5000000);
    for (const uint32_t storage : {0xC2A05u, 0x6B303u, 0x24CA4u, 0x3003055u}) // drawers, a wardrobe, a cupboard, a chest of a homestead
        REQUIRE(KeepsItsThings(storage));
    for (const uint32_t other : {0u, 0x845u, 0x3AC21u, 0x21363u, 0x3055u, 0x050C2A05u}) // a barrel and two chests among them
        REQUIRE_FALSE(KeepsItsThings(other));
}

TEST_CASE("Only the remains of the same species are added to an animal", "[gardner][encounter]")
{
    using namespace Gardner;
    const GameId cat{0,0x23AB5}, wolf{0,0x23ABE};
    Inventory bag;
    bag.Entries = {Stack(0x3AD6D, 1), Stack(0x6BC07, 1), Stack(0x3AD74, 1), Stack(0xF, 2)};
    REQUIRE(WildRemains(cat, bag).Entries.size() == 2);
    REQUIRE(WildRemains(wolf, bag).Entries.size() == 1);
    REQUIRE(WildRemains(wolf, {}).Entries.empty());
    REQUIRE(WildRemains({1,0x23ABE}, bag).Entries.empty());
    REQUIRE(WildRemains({0,0x14}, bag).Entries.empty());
    REQUIRE(WildRemains({}, bag).Entries.empty());
    REQUIRE(WildRemains(cat, WithheldInventory()).Entries.empty());

    Revival sample;
    REQUIRE_FALSE(sample.Confirm(true, 10.f));
    REQUIRE_FALSE(sample.Confirm(true, 10.f));
    REQUIRE_FALSE(sample.Confirm(false, 10.f));
    REQUIRE_FALSE(sample.Confirm(true, 10.f));
    REQUIRE_FALSE(sample.Confirm(true, 0.f));
    REQUIRE_FALSE(sample.Confirm(true, 12.f));
    REQUIRE_FALSE(sample.Confirm(true, 14.f));
    REQUIRE(sample.Confirm(true, 15.f));
    REQUIRE_FALSE(sample.Confirm(true, 16.f));
}

TEST_CASE("A fresh empty roll is provisional and personal loot cannot change a plain treasure plan", "[gardner][inventory]")
{
    using namespace Gardner;
    const GameId ref(0, 0xC791E), cell(0, 700);
    constexpr uint32_t base = 0x20671;
    REQUIRE(LootIds::TreasureChest(base));
    REQUIRE(RetiredTreasure::Waiting(ref, cell, base, {}));
    REQUIRE(RetiredTreasure::Waiting(ref, cell, base, WithheldInventory()));
    REQUIRE_FALSE(RetiredTreasure::Ready(ref, cell, base, {}));
    REQUIRE_FALSE(RetiredTreasure::Waiting(ref, cell, 0, {}));
    REQUIRE_FALSE(RetiredTreasure::Waiting({0, 0x39CF1}, cell, base, {}));
    Inventory raw;
    raw.Entries = {Stack(0xF, 50), Stack(0x2E4E2, 1), Stack(0xA44A1, 1), Stack(0xA26E2, 1)};
    raw.Entries[1].ExtraSoulLevel = 2;
    for (size_t i = 1; i < raw.Entries.size(); ++i)
    {
        REQUIRE(LootIds::Personal(raw.Entries[i].BaseId.BaseId));
        REQUIRE_FALSE(OrdinaryRollDelta(raw.Entries[i]));
    }
    const auto plain = TreasureStacks(raw);
    REQUIRE(MatchingContents(ChestStacks(raw, true), plain, false));
    REQUIRE_FALSE(MatchingContents(ChestStacks(raw, false), plain, false));
    REQUIRE(plain.Entries.size() == 1);
    REQUIRE(plain.Entries.front() == Stack(0xF, 50));
    REQUIRE(RetiredTreasure::Ready(ref, cell, base, RoundTrip(plain)));
    REQUIRE_FALSE(RetiredTreasure::Waiting(ref, cell, base, plain));
    Inventory theirs;
    theirs.Entries = {Stack(0xF, 80), Stack(0x12EB7, 1)};
    auto plan = GeneratedLootPlan(plain, theirs, false);
    REQUIRE(plan);
    REQUIRE(plan->size() == 2);
    REQUIRE(std::all_of(plan->begin(), plan->end(), OrdinaryRollDelta));
    auto different = raw;
    different.Entries[2].IsQuestItem = true;
    REQUIRE(TreasureStacks(different).LocalOnly);
    different = raw;
    different.Entries[2].LocalOnly = true;
    REQUIRE(TreasureStacks(different).LocalOnly);
    different = raw;
    different.Entries.front().ExtraHealth = 1.5f;
    REQUIRE_FALSE(RetiredTreasure::Ready(ref, cell, base, TreasureStacks(different)));
    different = raw;
    different.Entries.push_back(Stack(0xF, 1));
    REQUIRE_FALSE(RetiredTreasure::Ready(ref, cell, base, TreasureStacks(different)));
    different = raw;
    different.Entries.front().BaseId.ModId = 2;
    REQUIRE_FALSE(RetiredTreasure::Ready(ref, cell, base, TreasureStacks(different)));
    RetiredTreasure history;
    history.Record(ref, cell, {}, base, {});
    auto depleted = history.Take(ref, cell, {}, base, plain);
    REQUIRE(depleted);
    REQUIRE(depleted->Entries.empty());
    REQUIRE(GeneratedLootPlan(plain, *depleted, false));
}

TEST_CASE("The gold that always lies in a chest is not yet its roll", "[gardner][inventory]")
{
    using namespace Gardner;
    const GameId ref(0, 0xC791E), cell(0, 700);
    Inventory before, roll;
    before.Entries = {Stack(0xF, 20)};
    roll.Entries = {Stack(0xF, 83), Stack(0x1D4EC, 1), Stack(0x12EB7, 1)}; // the same gold and more of it, a torch and a sword
    for (const uint32_t base : {0x20659u, 0x20670u, 0x5418Eu})
    {
        REQUIRE(LootIds::TreasureChest(base));
        REQUIRE(AlwaysThere(base, 0xF, 20));
        REQUIRE_FALSE(AlwaysThere(base, 0xF, 21));
        REQUIRE_FALSE(AlwaysThere(base, 0xA, 20));
        REQUIRE(RetiredTreasure::Waiting(ref, cell, base, before));
        REQUIRE(RetiredTreasure::Waiting(ref, cell, base, WithheldInventory()));
        REQUIRE_FALSE(RetiredTreasure::Ready(ref, cell, base, before));
        REQUIRE_FALSE(RetiredTreasure::Waiting(ref, cell, base, roll));
        REQUIRE(RetiredTreasure::Ready(ref, cell, base, roll));
        // Somebody has left just that gold, or taken it and nothing else.
        for (const auto& left : {before, Inventory{}})
        {
            RetiredTreasure history;
            history.Record(ref, cell, {}, base, left);
            const auto prior = history.Take(ref, cell, {}, base, roll);
            REQUIRE((prior && *prior == left));
        }
    }
    // In any other chest they are a roll like any other.
    REQUIRE(RetiredTreasure::Ready(ref, cell, 0x20671, before));
    REQUIRE_FALSE(RetiredTreasure::Waiting(ref, cell, 0x20671, before));
    REQUIRE_FALSE(AlwaysThere(0x20671, 0xF, 20));
    auto other = before;
    other.Entries.front().Count = 25;
    REQUIRE(RetiredTreasure::Ready(ref, cell, 0x20670, other));
    // Chests that a mission of the war fills keep to themselves.
    REQUIRE_FALSE(LootIds::TreasureChest(0x10EE0B));
    REQUIRE_FALSE(LootIds::TreasureChest(0x10EE0C));
}

TEST_CASE("Several stacks change together or not at all", "[gardner][inventory]")
{
    using namespace Gardner;
    Inventory start;
    start.Entries = {Stack(0xF, 25), Stack(0x12EB7, 1)};
    const Vector<Inventory::Entry> plan{Stack(0xA, 3), Stack(0xF, -14), Stack(0x12EB7, -1)};
    for (int refused = 0; refused != 4; ++refused)
    {
        auto held = start;
        int moves = 0;
        const auto done = ChangeTogether(plan, false, [&] { return held; }, [&](const auto& acChange) { return ++moves != refused && held.AddOrRemoveEntry(acChange); });
        REQUIRE(done == (refused ? Swap::Kept : Swap::Done));
        if (refused)
            REQUIRE(MatchingContents(held, start, false));
        else
            REQUIRE((moves == 3 && held.Entries.size() == 2));
    }
    // One that can't work keeps all others from starting.
    auto special = start;
    special.Entries.back().ExtraHealth = 1.2f;
    for (const auto& [source, change] : {std::pair{start, Stack(0x12EB7, -2)}, {start, Stack(0x3619E, -1)}, {special, Stack(0x12EB7, -1)}, {start, Stack(0x3619E, 1, true)}, {WithheldInventory(), Stack(0xF, 1)}})
        REQUIRE(ChangeTogether({Stack(0xA, 3), change}, true, [&] { return source; }, [](const auto&) -> bool { FAIL("moved"); return true; }) == Swap::Kept);

    // The game can refuse the way back too, move something and say no, or leave a list that nobody can read. What lies there decides.
    for (int refused = 1; refused != 4; ++refused)
        for (int back = 0; back != 4; ++back)
            for (const bool moved : {false, true})
            {
                auto held = start;
                int moves = 0;
                const auto result = ChangeTogether(plan, false, [&] { return held; }, [&](const auto& acChange)
                {
                    const bool no = ++moves == refused || (moves > refused && moves - refused <= back);
                    if (!no || (moved && moves == refused))
                        held.AddOrRemoveEntry(acChange);
                    return !no;
                });
                REQUIRE((result == Swap::Kept) == MatchingContents(held, start, false));
                REQUIRE((result == Swap::Half) == !MatchingContents(held, start, false));
            }
    bool broken = false;
    int added = 0;
    auto held = start;
    const auto result = ChangeTogether(plan, false, [&] { return broken ? WithheldInventory() : held; }, [&](const auto& acChange)
    {
        added += acChange.Count > 0;
        return !(broken = acChange.Count < 0) && held.AddOrRemoveEntry(acChange);
    });
    REQUIRE((result == Swap::Half && added == 1));
}

TEST_CASE("What is stuck between two rolls stays shut for a while", "[gardner][inventory]")
{
    using namespace Gardner;
    using namespace std::chrono_literals;
    const HalfSwap::Clock::time_point start{1h};
    using By = HalfSwap::By;
    HalfSwap half;
    half.Note(Swap::Kept, start, By::Roll);
    REQUIRE((!half.Shut(start) && half.Next == start + 250ms));
    half.Note(Swap::Half, start, By::Roll);
    // A new look that changes nothing leaves it between the two, and one that fails again gets no more time.
    half.Note(Swap::Kept, start + 1s, By::Roll);
    half.Note(Swap::Half, start + 2s, By::Roll);
    REQUIRE((half.Shut(start) && half.Shut(start + 4999ms) && !half.Shut(start + 5s)));
    // While a menu is open nothing can be tried, so that time doesn't count. The time between two menus does.
    half.Look(start + 1s, false);
    half.Look(start + 3s, true);
    half.Look(start + 4s, true);
    REQUIRE((half.Shut(start + 7999ms) && !half.Shut(start + 8s)));
    half.Look(start + 6s, false);
    half.Look(start + 7s, true);
    REQUIRE((half.Shut(start + 8999ms) && !half.Shut(start + 9s)));
    // Once it is over, no menu brings it back.
    half.Look(start + 9s, false);
    half.Look(start + 20s, true);
    half.Note(Swap::Half, start + 21s, By::Roll);
    REQUIRE_FALSE(half.Shut(start + 21s));
    {
        // It got stuck between two looks. Only what came after that is given back.
        HalfSwap late;
        late.Look(start, true);
        late.Note(Swap::Half, start + 2s, By::Roll);
        late.Look(start + 3s, true);
        REQUIRE((late.Shut(start + 7999ms) && !late.Shut(start + 8s)));
    }
    half.Note(Swap::Done, start + 22s, By::Roll);
    half.Note(Swap::Half, start + 23s, By::Roll);
    REQUIRE(half.Shut(start + 23s));
    half.Note(Swap::Done, start + 24s, By::Roll);
    REQUIRE_FALSE(half.Shut(start + 24s));

    // Whatever looks at a part alone settles only what it got stuck with itself. A whole roll settles everything.
    for (const By stuck : {By::Death, By::Spoils, By::Roll})
        for (const By done : {By::Death, By::Spoils, By::Roll})
        {
            HalfSwap one;
            one.Note(Swap::Half, start, stuck);
            REQUIRE((one.Shut(start, stuck) && one.Shut(start, done) == (done == stuck)));
            one.Note(Swap::Done, start, done);
            REQUIRE(one.Shut(start) == (done != stuck && done != By::Roll));
            // Two at once need whatever covers both.
            one = {};
            one.Note(Swap::Half, start, stuck);
            one.Note(Swap::Half, start, done);
            one.Note(Swap::Done, start, std::min(stuck, done));
            REQUIRE(one.Shut(start) == (stuck != done));
        }
}

TEST_CASE("A chest catches up only on withdrawals and only from its remembered contents", "[gardner][inventory]")
{
    using namespace Gardner;
    Inventory seen, remote;
    seen.Entries = {Stack(0xF, 50), Stack(0xA, 3), Stack(0x12EB7, 1)};
    remote.Entries = {Stack(0xF, 20), Stack(0xA, 3)};
    const auto missed = MissedWithdrawals(seen, seen, remote);
    REQUIRE(missed);
    REQUIRE(missed->size() == 2);
    REQUIRE(std::all_of(missed->begin(), missed->end(), [](const auto& item) { return item.Count < 0; }));
    REQUIRE(MissedWithdrawals(seen, seen, {}));
    REQUIRE_FALSE(MissedWithdrawals(seen, seen, seen));
    REQUIRE_FALSE(MissedWithdrawals(seen, seen, WithheldInventory()));
    auto changed = seen;
    changed.Entries.front().Count = 49;
    REQUIRE_FALSE(MissedWithdrawals(changed, seen, remote));
    remote.Entries.push_back(Stack(0x12EB7, 2));
    REQUIRE_FALSE(MissedWithdrawals(seen, seen, remote));
}

TEST_CASE("Contact sums only a bounded burst from one current member", "[gardner][target]")
{
    Gardner::Pursuit fight;
    fight.Hit(1, 1000, 10, .5f);
    fight.Hit(1, 1200, 10, .25f);
    fight.Hit(1, 1251, 10, .5f);
    REQUIRE_FALSE(fight.CloseContact(1251, 10, 10.f));
    fight.Hit(2, 1300, 10, .5f);
    REQUIRE_FALSE(fight.CloseContact(1300, 10, 10.f));
    fight.Hit(2, 1400, 11, .5f);
    fight.Hit(2, 1450, 11, std::numeric_limits<float>::infinity());
    REQUIRE_FALSE(fight.CloseContact(1450, 11, 10.f));
    fight.Hit(2, 1650, 11, .5f);
    REQUIRE(fight.CloseContact(1650, 11, 10.f));
    fight.Hit(2, 1600, 11, .5f);
    REQUIRE_FALSE(fight.CloseContact(1600, 11, 10.f));
}

TEST_CASE("Close contact requires a measured hit and the original party", "[gardner][target]")
{
    using namespace Gardner;
    Pursuit fight;
    fight.Hit(8, 1000, 10, 0.5f);
    REQUIRE_FALSE(fight.CloseContact(1050, 10, 50.f));
    fight.Hit(8, 1100, 10, 16.f);
    REQUIRE_FALSE(fight.CloseContact(1050, 10, 50.f));
    REQUIRE_FALSE(fight.CloseContact(1150, 0, 50.f));
    REQUIRE_FALSE(fight.CloseContact(1150, 11, 50.f));
    REQUIRE_FALSE(fight.CloseContact(1150, 10, 385.f));
    REQUIRE_FALSE(fight.CloseContact(1150, 10, std::numeric_limits<float>::quiet_NaN()));
    REQUIRE_FALSE(fight.CloseContact(2901, 10, 50.f));
    REQUIRE(fight.CloseContact(1150, 10, 384.f));
    REQUIRE(fight.PreferStriker(1200, 320.f, 10.f, false, true));
    fight.VerifyTarget(1200);
    REQUIRE_FALSE(fight.Checking(1599));
    REQUIRE(fight.Checking(1600));
    REQUIRE_FALSE(fight.Checking(2501));
    fight.Hit(9, 1700, 10, 12.f);
    REQUIRE_FALSE(fight.Checking(1700));
    REQUIRE_FALSE(fight.PreferStriker(1710, 45.f, 400.f, false, true));
    fight.Hit(9, 1750, 11, 0.5f);
    REQUIRE_FALSE(fight.CloseContact(1750, 11, 80.f));
    fight.Hit(9, 7000, 11, 6.f);
    REQUIRE(fight.PreferStriker(7100, 128.f, 20.f, false, true));
    Factions factions;
    REQUIRE_FALSE(PatrolOrTroll(factions));
    auto& troop = factions.NpcFactions.emplace_back();
    troop.Id = GameId(0, 0xB80F7);
    troop.Rank = 0;
    REQUIRE(PatrolOrTroll(factions));
    auto& change = factions.ExtraFactions.emplace_back();
    change = troop;
    change.Rank = -1;
    REQUIRE_FALSE(PatrolOrTroll(factions));
    change.Id = GameId(0, 0x5C84E);
    change.Rank = 0;
    REQUIRE(PlayerFollower(factions));
    REQUIRE_FALSE(PatrolOrTroll(factions));
    change.Rank = -1;
    REQUIRE(PatrolOrTroll(factions));
    troop.Id = GameId(0, 0x435A1);
    REQUIRE(PatrolOrTroll(factions));
    troop.Id = GameId(1, 0x435A1);
    REQUIRE_FALSE(PatrolOrTroll(factions));
}

TEST_CASE("A kill of the party counts for half an hour for whoever comes late")
{
    using Gardner::kLateFall;
    Gardner::LateFalls falls;
    const GameId dragon(0, 0x5A6CA), chief(0, 0x20005), made(0xFFFFFFFF, 0x20005);
    const std::vector<std::string> party{"First", "Second"};
    REQUIRE_FALSE(falls.Find(dragon, 1000, "First"));
    falls.Record(dragon, 7, 1000, party);
    falls.Record(chief, 0, 2000, party);
    falls.Record(made, 7, 2000, party);
    REQUIRE(falls.Find(dragon, 1000, "First") == 7u);
    REQUIRE_FALSE(falls.Find(dragon, 1000, "Newcomer")); // They were not in the party yet.
    REQUIRE(falls.Find(dragon, 1000 + kLateFall - 1, "Second") == 7u);
    REQUIRE_FALSE(falls.Find(dragon, 1000 + kLateFall, "Second"));
    REQUIRE(falls.Find(chief, 3000, "Second") == 0u); // They have fallen, and nobody can say whose blow it was.
    REQUIRE_FALSE(falls.Find(made, 3000, "Second"));
    // Two seconds are left for the news of both. One means that the order has not been taken at all, nothing that nobody can say.
    REQUIRE(falls.Find(dragon, 61000, "Second", 58000) == 7u);
    REQUIRE_FALSE(falls.Find(dragon, 61000, "Second", 57999));
    REQUIRE(falls.Find(dragon, 61000, "Second", 90000) == 7u);
    REQUIRE_FALSE(falls.Find(dragon, 61000, "Second", 1));
    REQUIRE(falls.Find(dragon, 1500, "Second", 1) == 7u);
    REQUIRE(falls.Find(dragon, 61000, "Second", 0) == 7u);
    // Somebody's own body is news once, and none if the party has just lost the same one.
    REQUIRE_FALSE(falls.IsNews(dragon, 2000, 7));
    REQUIRE_FALSE(falls.IsNews(dragon, 2000 + kLateFall, 7));
    REQUIRE(falls.IsNews(dragon, 2000 + kLateFall, 8));
    REQUIRE_FALSE(falls.IsNews(dragon, 2000 + kLateFall, 8));
    REQUIRE(falls.IsNews(GameId(0, 0x1), 2000, 7));
    falls.Forget(GameId(0, 0x1));
    REQUIRE(falls.IsNews(GameId(0, 0x1), 2000, 7));
    falls.Record(dragon, 8, 5000 + kLateFall, party);
    REQUIRE(falls.Find(dragon, 6000 + kLateFall, "Second") == 8u);
    falls.Record(dragon, 0, 7000 + kLateFall, {"First", "Second", "Newcomer"}); // A trap got the newcomer's one.
    REQUIRE(falls.Find(dragon, 8000 + kLateFall, "Newcomer") == 8u);
    REQUIRE(falls.Find(dragon, 8000 + kLateFall, "Second") == 8u);
    falls.Forget(dragon);
    REQUIRE_FALSE(falls.Find(dragon, 6000 + kLateFall, "Second"));
    for (uint32_t i = 1; i <= 3000; ++i)
        falls.Record(GameId(0, 0x1000 + i), i, 10000, party);
    REQUIRE(falls.Find(chief, 11000, "Second") == 0u);
    REQUIRE_FALSE(falls.Find(GameId(0, 0x1000 + 3000), 11000, "Second"));
    falls.Record(dragon, 9, 10000 + kLateFall, party); // The old ones make room.
    REQUIRE(falls.Find(dragon, 10000 + kLateFall, "Second") == 9u);
}
