#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <optional>
#include <catch2/catch.hpp>
#include <Gardner/OwnersThings.h>

using Gardner::OwnersThings;

namespace
{
constexpr uint32_t gold = 0xF, arrows = 0x1397D, pelt = 0x3AD74;

Inventory::Entry Stack(uint32_t aId, int32_t aCount, bool aWorn = false)
{
    Inventory::Entry result{};
    result.BaseId = GameId(0, aId);
    result.Count = aCount;
    result.ExtraWorn = aWorn;
    return result;
}

int32_t Count(const OwnersThings& acThings, uint32_t aId)
{
    GameId id(0, aId);
    return acThings.Content.GetEntryCountById(id);
}
}

TEST_CASE("The things of a copy count along with the server", "[gardner][inventory]")
{
    OwnersThings things;
    things.Content.Entries = {Stack(gold, 10), Stack(arrows, 18, true)};

    SECTION("whoever takes")
    {
        things.Move(Stack(gold, -4));
        REQUIRE(Count(things, gold) == 6);
        things.Follow(Stack(gold, -1), 6);
        REQUIRE(Count(things, gold) == 5);
        things.Follow(Stack(arrows, -18), 18);
        REQUIRE(things.Content.Entries.size() == 1);
        things.Move(Stack(arrows, -18)); // nothing left to take
        things.Move(Stack(gold, -5));
        REQUIRE(things.Content.Entries.empty());
        REQUIRE_FALSE(things.Own);
    }
    SECTION("also when something went past this game")
    {
        // A friend was faster. The server counts without what this player has just taken.
        things.Move(Stack(gold, -10));
        things.Follow(Stack(gold, -3), 10);
        REQUIRE(Count(things, gold) == 7);
        things.Follow(Stack(pelt, 1), 2);
        REQUIRE(Count(things, pelt) == 3);
        // This player's take came after that and was turned down, so all seven are still there.
        things.Move(Stack(gold, -7));
        things.Set(GameId(0, gold), 7);
        things.Set(GameId(0, pelt), 0);
        REQUIRE((Count(things, gold) == 7 && things.Content.Entries.size() == 2 && !things.Own));
    }
    SECTION("and a deposit of this player ends every change")
    {
        things.Move(Stack(gold, 5));
        REQUIRE(things.Own);
        REQUIRE(Count(things, gold) == 10); // The server says when it counts it.
        things.Follow(Stack(gold, 5), 10);
        REQUIRE(Count(things, gold) == 15);
    }
    SECTION("What comes into being with the death is added once")
    {
        things.Settled = true;
        things.Tries = OwnersThings::MostTries;
        REQUIRE_FALSE(things.Soon());
        Inventory more;
        more.Entries = {Stack(pelt, 2), Stack(gold, 10)};
        things.Die(more);
        REQUIRE((Count(things, pelt) == 2 && Count(things, gold) == 10));
        REQUIRE((!things.Settled && things.Soon()));
        things.Die(more);
        REQUIRE(Count(things, pelt) == 2);
    }
    SECTION("and nothing is known of a list that never came")
    {
        things.Content = Gardner::WithheldInventory();
        things.Follow(Stack(gold, -3), 10);
        Inventory more;
        more.Entries = {Stack(pelt, 2)};
        things.Die(more);
        REQUIRE((things.Content == Gardner::WithheldInventory() && !things.Soon()));
    }
}
