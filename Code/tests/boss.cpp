#include <catch2/catch.hpp>

#include <Gardner/Boss.h>

#include <limits>
#include <vector>

using namespace Gardner;

TEST_CASE("A blow against a boss is told once")
{
    BossHealth health;
    REQUIRE(health.Look(1, 1.f) == 0.f);                 // the first look
    REQUIRE(health.Look(1, 0.75f) == 0.25f);
    REQUIRE(health.Look(1, 0.75f) == 0.f);
    REQUIRE(health.Look(1, 0.7475f) == 0.f);             // a scratch
    REQUIRE(health.Look(1, 0.7425f) == Approx(0.0075f)); // together with the next one
    REQUIRE(health.Look(1, 1.f) == 0.f);                 // healed
    REQUIRE(health.Look(1, 0.5f) == 0.5f);
    REQUIRE(health.Look(2, 0.25f) == 0.f);               // another body
    REQUIRE(health.Look(2, 0.f) == 0.25f);
}

TEST_CASE("A partner's blow is never the last one and never comes back")
{
    BossHealth health;
    REQUIRE(health.Look(1, 1.f) == 0.f);
    REQUIRE(health.Take(800.f, 800.f, 0.25f) == 600.f);
    REQUIRE(health.Look(1, 0.75f) == 0.f);
    // This player struck as well since the last look.
    REQUIRE(health.Take(400.f, 800.f, 0.25f) == 200.f);
    REQUIRE(health.Look(1, 0.25f) == 0.25f);
    REQUIRE(health.Take(200.f, 800.f, 1.f) == 1.f);
    REQUIRE(health.Look(1, 1.f / 800.f) == 0.f);
    for (const float little : {1.f, 0.25f, 0.f, -20.f})
        REQUIRE(health.Take(little, 800.f, 1.f) == little);
}

TEST_CASE("Nobody has two fights")
{
    std::vector<std::pair<uint32_t, uint32_t>> roles;
    for (const auto& role : kBossFights)
        roles.emplace_back(role.Quest, role.Role);
    for (const auto& role : kKneeling)
        roles.emplace_back(role.Quest, role.Role);
    std::ranges::sort(roles);
    REQUIRE(std::ranges::adjacent_find(roles) == roles.end());
}

TEST_CASE("Only a sensible share of a known fight counts")
{
    constexpr uint8_t kFights = std::size(kBossFights);
    REQUIRE((BossWound{0, 1.f}.Valid() && BossWound{kFights - 1, 0.005f}.Valid()));
    REQUIRE_FALSE((BossWound{kFights, 0.5f}.Valid() || BossWound{255, 0.5f}.Valid()));
    for (const float share : {0.f, -0.5f, 1.01f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        REQUIRE_FALSE(BossWound{0, share}.Valid());
}
