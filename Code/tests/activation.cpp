#include <catch2/catch.hpp>
#include <Gardner/Activation.h>

using Gardner::CarriedTogether;
using Gardner::MovesTogether;
using Gardner::OpensTogether;
using Gardner::Touched;

namespace
{
constexpr Touched Door(uint32_t aReference) noexcept
{
    return {.Reference = aReference, .Door = true};
}

// Doors of Whiterun, Riften and a barrow, a display case and a door on Solstheim
constexpr uint32_t Plain[] = {0x94190, 0x1C5BD, 0x1A297, 0x30321, 0x4035014};
}

TEST_CASE("A plain door moves in both games", "[gardner.activation]")
{
    for (uint32_t id : Plain)
        REQUIRE(MovesTogether(Door(id)));

    // The same door leads somewhere else, a quest has taken it, or it is locked.
    auto door = Door(Plain[0]);
    door.Door = false;
    REQUIRE_FALSE(MovesTogether(door));
    door = Door(Plain[0]);
    door.Held = true;
    REQUIRE_FALSE(MovesTogether(door));
    door = Door(Plain[0]);
    door.Locked = true;
    REQUIRE_FALSE(MovesTogether(door));
}

TEST_CASE("A door with a story of its own stays in one game", "[gardner.activation]")
{
    // The whispering door, the embassy's kitchen, the way into the Thieves Guild, the head at Sky Haven, a trapped door
    for (uint32_t id : {0x4A38Cu, 0x33F4Bu, 0xC19C0u, 0x6AEF2u, 0x19D61u, 0x43FFFu})
        REQUIRE_FALSE(MovesTogether(Door(id)));

    // Nobody has read what a mod's door does, or one that a script has just placed.
    for (uint32_t id : {0x05000801u, 0x06094190u, 0xFE000801u, 0xFF000801u, UINT32_MAX})
        REQUIRE_FALSE(MovesTogether(Door(id)));
    REQUIRE(MovesTogether(Door(0x04FFFFFF)));
}

TEST_CASE("Only levers that open a plain door, a gate, or something once and for all, are shared", "[gardner.activation]")
{
    constexpr uint8_t Closed = Gardner::ClosedDoor;
    REQUIRE(MovesTogether({.Reference = 0x460CA, .OpenState = Closed})); // a hidden door in Bleak Falls Barrow
    REQUIRE(MovesTogether({.Reference = 0x3B03A}));                      // the gates of Angarvunde
    REQUIRE_FALSE(MovesTogether({.Reference = 0x460CA, .Held = true, .OpenState = Closed}));

    // Nobody closes it behind a partner, who can't open it by hand. It is open, on its way, or not there. The third one is the way
    // past the spikes at Bthardamz, then a portcullis, two raised bridges, and the chain that stops the blades in a barrow.
    for (uint32_t id : {0x460CAu, 0x5A88Bu, 0x1F106u, 0x7401Cu, 0x9D31Bu, 0xFDA45u})
        for (uint8_t state = 0; state < 6; ++state)
            REQUIRE(MovesTogether({.Reference = id, .OpenState = state}) == (state == Closed));

    // A lever with a role in a quest, although a free one lowers the same bridge, and one that starts a trap
    for (uint32_t id : {0xB6C8Cu, 0x1F110u})
        for (uint8_t state = 0; state < 6; ++state)
            REQUIRE_FALSE(MovesTogether({.Reference = id, .OpenState = state}));

    // The way to Sovngarde, a pillar and a mask of a quest, a door that takes two swords, two levers with a quest behind them,
    // two over a pit with spikes, a keyhole, a ring, two pillars, a shrine, a mannequin, a pine and nothing at all
    for (uint32_t id : {0x27ACCu, 0x83041u, 0xF8488u, 0xCDDA4u, 0x236F5u, 0x34F55u, 0x45ACCu, 0x8E211u, 0x4E2B9u, 0x4E2BCu, 0xAA8CBu,
                        0x723EBu, 0xD9882u, 0x1028FEu, 0x2E70Du, 0u, UINT32_MAX})
        REQUIRE_FALSE(MovesTogether({.Reference = id, .OpenState = Closed}));
}

TEST_CASE("Two levers of the same gate stand for one thing that moves", "[gardner.activation]")
{
    using Gardner::MovedBy;
    REQUIRE((MovedBy(0xC3B27) == 0x2AD21 && MovedBy(0xC3B29) == 0x2AD21));
    REQUIRE((MovedBy(0x460CA) == 0x45F3C && MovedBy(0x45F3C) == 0x45F3C)); // a lever and the door that also opens by hand
    for (uint32_t id : {0x3B03Au, Plain[0], 0x4E2B9u, 0u, UINT32_MAX})
        REQUIRE(MovedBy(id) == id);
}

TEST_CASE("A picked lock opens for the party only if it has no key and no part in a story", "[gardner.activation]")
{
    auto door = Door(Plain[0]);
    door.Locked = true;
    const Touched chest{.Reference = 0x9A5B7, .Locked = true};
    for (uint32_t level : {0u, 1u, 25u, 50u, 75u, 100u, 255u})
    {
        const auto lock = static_cast<uint8_t>(level);
        REQUIRE(OpensTogether(door, false, lock, false) == (level < 255));
        REQUIRE(OpensTogether(chest, true, lock, false) == (level < 255));
        REQUIRE_FALSE(OpensTogether(door, false, lock, true));
        REQUIRE_FALSE(OpensTogether(chest, true, lock, true));
    }

    REQUIRE_FALSE(OpensTogether({.Reference = Plain[0], .Door = true, .Held = true}, false, 50, false));
    REQUIRE_FALSE(OpensTogether({.Reference = 0x9A5B7, .Held = true}, true, 50, false));
    REQUIRE_FALSE(OpensTogether(Door(0x33F4B), false, 50, false));
    for (uint32_t id : {0x05000801u, 0xFE000801u, 0xFF000801u})
    {
        REQUIRE_FALSE(OpensTogether(Door(id), false, 50, false));
        REQUIRE_FALSE(OpensTogether({.Reference = id}, true, 50, false));
    }
    // The way into another place, a lever, and a chest that keeps one player's own things
    for (uint32_t id : {Plain[0], 0x460CAu, 0x9A5B7u})
        REQUIRE_FALSE(OpensTogether({.Reference = id, .Locked = true}, false, 50, false));
}

TEST_CASE("A weapon that an NPC grabs stays in one game if it lay there only once", "[gardner.activation]")
{
    constexpr uint32_t Placed = 0xD8096, Dropped = 0xFF000801;
    // An iron and a steel sword, a long bow, a Falmer axe and a healing potion
    for (uint32_t base : {0x12EB7u, 0x13989u, 0x3B562u, 0x302CDu, 0x3EADEu})
        REQUIRE((CarriedTogether(Placed, base) && CarriedTogether(Dropped, base)));

    // The Longhammer, Bolar's Oathblade, Froki's Bow, the Bloodskal Blade, Horksbane, and what a mod adds. An NPC who has dropped
    // one had it in both games.
    for (uint32_t base : {0xAE085u, 0xC1989u, 0xC0186u, 0x401AEA4u, 0x4026490u, 0x05000801u})
    {
        REQUIRE_FALSE(CarriedTogether(Placed, base));
        REQUIRE(CarriedTogether(Dropped, base));
    }
}

TEST_CASE("The lists of levers and doors can be searched and agree with each other", "[gardner.activation]")
{
    for (size_t i = 1; i < std::size(Gardner::Movers); ++i)
        REQUIRE(Gardner::Movers[i - 1].Lever < Gardner::Movers[i].Lever);
    for (size_t i = 1; i < std::size(Gardner::PersonalDoors); ++i)
        REQUIRE(Gardner::PersonalDoors[i - 1] < Gardner::PersonalDoors[i]);

    for (const auto& mover : Gardner::Movers)
    {
        REQUIRE(Gardner::FindMover(mover.Lever) == &mover);
        REQUIRE((!mover.Part || mover.Gate || MovesTogether(Door(mover.Part))));
        REQUIRE(mover.Gate <= std::size(Gardner::GateScripts));
        REQUIRE((!mover.Gate || mover.Part));
    }
    for (size_t i = 1; i < std::size(Gardner::Ways); ++i)
        REQUIRE(Gardner::Ways[i - 1].Thing < Gardner::Ways[i].Thing);
    for (size_t i = 1; i < std::size(Gardner::Pictures); ++i)
        REQUIRE(Gardner::Pictures[i - 1].Thing < Gardner::Pictures[i].Thing);
    REQUIRE(std::is_sorted(std::begin(Gardner::Fuels), std::end(Gardner::Fuels)));
}
