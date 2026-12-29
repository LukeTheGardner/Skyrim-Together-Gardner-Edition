#include <Gardner/GeneratedEffects.h>
#include <catch2/catch.hpp>

using Gardner::PersonalEffect;
using Gardner::WeatherEffect;

TEST_CASE("Magic that belongs to one player's story stays in that player's game", "[gardner.effects]")
{
    // A ritual spell of the College, Brelyna's practice, Shalidor's Insights, a shrine on the way to High Hrothgar, the Skull
    // of Corruption, the potion of blood, Neloth's experiment, Bend Will on a dragon, the Dremora butler, a werewolf's howl
    // for wolves, a night's rest
    for (uint32_t effect : {0xB323Fu, 0xEA5EBu, 0x106B11u, 0x1076EDu, 0x1076FFu, 0x10A2DBu, 0xA0D94u, 0x2018EF4u, 0x401CDE4u, 0x40179E0u, 0x401FF22u,
                            0xCF79Cu, 0x10D968u})
        REQUIRE(PersonalEffect(effect));
    // The first and the last one of the list
    REQUIRE(PersonalEffect(0x49454));
    REQUIRE(PersonalEffect(0x403D026));

    // Healing, fire, a poison, paralysis, calm, a soul trap, an armor spell and invisibility reach everybody as before.
    for (uint32_t effect : {0x1CEA7u, 0x12F03u, 0x3A2B6u, 0x1EA6Eu, 0x4DEE7u, 0xD799Fu, 0x59B7Bu, 0x1EA6Au})
        REQUIRE_FALSE(PersonalEffect(effect));
    // So does what the others have to see: the change into a werewolf, a werebear and a vampire lord, and a vampire lord's mist.
    for (uint32_t effect : {0x92C45u, 0xF8209u, 0x401E179u, 0x4036618u, 0x200283Cu, 0x200283Eu, 0x201A321u})
        REQUIRE_FALSE(PersonalEffect(effect));
    // Only the game of the victim's owner can carry out a kill by Mehrunes' Razor.
    REQUIRE_FALSE(PersonalEffect(0x91AE5));
    // Every quest in the party waits for what these bosses do: Harkon's bats, his change of form, his shield and his mist,
    // Miraak's shout at a dragon and Mercer's charm on Brynjolf.
    for (uint32_t effect : {0x200E654u, 0x2011997u, 0x200D1C5u, 0x200D651u, 0x4034812u, 0xFDBC5u})
        REQUIRE_FALSE(PersonalEffect(effect));
    REQUIRE_FALSE(PersonalEffect(0));
    REQUIRE_FALSE(PersonalEffect(0xFF000801));
}

TEST_CASE("Only spells that change the sky are kept from strangers for that", "[gardner.effects]")
{
    // Clear Skies, Storm Call and the arrows of Auriel's Bow
    for (uint32_t effect : {0x78B9Du, 0x78B9Fu, 0x78BA1u, 0xD5E81u, 0xE3F09u, 0xE3F0Au, 0x200CE10u, 0x2018C5Au})
        REQUIRE(WeatherEffect(effect));
    // The lightning of the storm, fire and healing
    for (uint32_t effect : {0xE4CB6u, 0x12F03u, 0x1CEA7u, 0u})
        REQUIRE_FALSE(WeatherEffect(effect));
    // In the party a storm is everybody's, so the story list must not hold it back.
    REQUIRE_FALSE(PersonalEffect(0xD5E81));
    REQUIRE_FALSE(PersonalEffect(0x78B9D));
}
