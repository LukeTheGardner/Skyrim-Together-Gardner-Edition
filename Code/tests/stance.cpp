#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <optional>
#include <catch2/catch.hpp>

// Plain code without a call to the game
#include "../client/Games/ActorExtension.h"

namespace
{
constexpr uint32_t other = 0x40001; // bits that have nothing to do with the weapon
constexpr uint32_t State(uint32_t aWeapon) { return aWeapon << 5; }
}

TEST_CASE("A new body keeps its weapon away until it draws", "[stance]")
{
    ActorExtension body;
    REQUIRE(body.FollowStance(State(0), other | State(0)) == (other | State(0)));
    // The owner drew before this body was here. Only the rest of the state is copied.
    REQUIRE(body.FollowStance(State(0), other | State(3)) == (other | State(0)));
    REQUIRE(body.FollowStance(State(1) | 2, other | State(3)) == (other | State(1)));
    REQUIRE(body.FollowStance(State(2), State(4)) == State(2));
    // It has drawn. From here on it follows again, also when something else touched its own state.
    REQUIRE(body.FollowStance(State(3), other | State(3)) == (other | State(3)));
    REQUIRE(body.FollowStance(State(1), State(3)) == State(3));
    REQUIRE(body.FollowStance(State(3), State(5)) == State(5));
}

TEST_CASE("Soldiers of two saves in which the war stands differently keep apart", "[gardner.garrison]")
{
    const auto soldier = [](bool aImperial, bool aSons, bool aTheirs)
    {
        ActorExtension body;
        body.SetSoldier(aImperial, aSons, aTheirs);
        return body;
    };
    const auto ours = soldier(true, false, false), theirs = soldier(false, true, true);
    REQUIRE((ours.KeepsApart(theirs) && theirs.KeepsApart(ours)));
    REQUIRE((theirs.IsTheirSoldier() && !ours.IsTheirSoldier()));
    // Both in one save, or both in the partner's, fight as their quests want it.
    REQUIRE_FALSE(ours.KeepsApart(soldier(false, true, false)));
    REQUIRE_FALSE(theirs.KeepsApart(soldier(true, false, true)));
    // The same side, and everybody who is no soldier: this player, companions, enemies, animals
    REQUIRE_FALSE(ours.KeepsApart(soldier(true, false, true)));
    REQUIRE_FALSE(ours.KeepsApart(ours));
    REQUIRE_FALSE(theirs.KeepsApart(ActorExtension{}));
    REQUIRE_FALSE(ActorExtension{}.KeepsApart(theirs));
    // The mark goes with its reason and leaves everything else as it is.
    auto body = theirs;
    body.SetReplica();
    body.SetPrivate(true);
    body.SetSoldier(false, false, false);
    REQUIRE_FALSE(ours.KeepsApart(body));
    REQUIRE((body.IsReplica() && body.IsPrivate() && !body.IsTheirSoldier()));
}

TEST_CASE("A body that plays its owner's draw or sheathe follows at once", "[stance]")
{
    ActorExtension body;
    REQUIRE(body.FollowStance(State(0), State(1)) == State(1));
    body.PlayedMove(0x132AF, "WeapEquip");
    REQUIRE(body.FollowStance(State(1), State(3)) == State(3));
    // A sheathe that never arrived leaves the weapon in the hand until the body is told.
    REQUIRE(body.FollowStance(State(3), State(0)) == State(3));
    body.PlayedMove(0x46BAF, "Unequip");
    REQUIRE(body.FollowStance(State(4), State(0)) == State(0));
    REQUIRE(body.FollowStance(State(0), State(3)) == State(0));
}

TEST_CASE("The attack button draws, an attack does not", "[stance]")
{
    for (const auto* event : {"WeapEquip", "weapEquip", "Magic_Equip", "combatStanceStart"})
    {
        ActorExtension body;
        body.PlayedMove(0x13005, event);
        REQUIRE(body.FollowStance(State(0), State(3)) == State(3));
    }
    for (const auto* event : {"attackStart", "bowAttackStart", "MRh_SpellAimedStart", "WeapOutRightReplaceForceEquip", ""})
    {
        ActorExtension body;
        body.PlayedMove(0x13005, event);
        REQUIRE(body.FollowStance(State(0), State(3)) == State(0));
    }
}
