#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vector_relational.hpp>
#include <set>
#include <string>
#include <catch2/catch.hpp>
#include <Gardner/PartyDrop.h>

namespace
{
bool Gift(uint32_t aBase, uint32_t aMod = 0)
{
    GameId id;
    id.ModId = aMod;
    id.BaseId = aBase;
    return Gardner::Transferable(id);
}
}

TEST_CASE("An ordinary thing can go to a friend, but nothing that a quest wants or gives", "[gardner.gifts]")
{
    // A potato, farm clothes, light elven armor, robes of a necromancer, iron armor, mammoth cheese
    for (const uint32_t base : {0x64B41u, 0x1BE1Au, 0x105F12u, 0xC36EAu, 0x12E49u, 0x669A3u})
        REQUIRE(Gift(base));
    // The mask of a dragon priest, the shield of a prince, a hunter's reward, better armor of the guild, a general's armor, gold
    for (const uint32_t base : {0x61CB9u, 0x45F96u, 0x107E2Du, 0xD3ACCu, 0x5CBFEu, 0xFu, 0u})
        REQUIRE_FALSE(Gift(base));
    // The same number in another file is another thing.
    REQUIRE_FALSE(Gift(0x64B41, 1));
    REQUIRE(std::is_sorted(std::begin(Gardner::GiftIds), std::end(Gardner::GiftIds)));
}

TEST_CASE("Every reason to keep a drop private has its own words", "[gardner.gifts]")
{
    std::set<std::string> texts{""};
    for (int reason = 1; reason <= static_cast<int>(Gardner::OnlyYours::Stolen); ++reason)
        REQUIRE(texts.insert(Gardner::Why(static_cast<Gardner::OnlyYours>(reason))).second);
    REQUIRE(std::string(Gardner::Why(Gardner::OnlyYours::No)).empty());
}
