#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>

// Some quests lead a fight from step to step, and some wait until somebody goes down on their knees. A copy never does that,
// so every save has one of its own. A blow against one of them still counts for everybody in the party who is there.
// Tools/early_deaths.py in the lab has a reason for each of them and looks for others in the game's data.
namespace Gardner
{
// The quest and its role for whoever it lets fight right now. Harkon changes between two bodies.
struct BossFight
{
    uint32_t Quest, Role;
};
inline constexpr BossFight kBossFights[] = {
    {0x2007C25, 1},   // Harkon
    {0x40179D7, 1},   // Miraak on his tower
    {0x4017F8F, 1},   // Miraak at the first meeting
    {0x36193, 61},    // Alduin at the Throat of the World
    {0x44C56, 4},     // Odahviing in Dragonsreach
    {0x20098CB, 3},   // the Moth Priest under a spell, for the Dawnguard
    {0x2004C3D, 3},   // and for the vampires
    {0x402A86C, 0},   // Ildari, whose heart stone can only be taken while she kneels
    {0xD1444, 14},    // the general who loses the war
    {0x4F8BF, 45},    // the jarl of Whiterun when the city falls
    {0xE4D31, 12},    // the three brothers in Reachwater Rock, who get up again after their last blow
    {0xE4D31, 14},
    {0xE4D31, 18},
    {0x3AD4A, 2},     // Halldir, who splits into three once this player has hurt him, and the three. Only their deaths bring him back.
    {0x3AD4A, 3},
    {0x3AD4A, 4},
    {0x3AD4A, 5},
};
// Others who kneel, but not in a fight that a party could share
inline constexpr BossFight kKneeling[] = {
    {0x22F08, 0},     // Logrolf, whom the player beats for Molag Bal
    {0xA3EBC, 0},     // Vilkas, who tests a new companion
    {0x2B272, 5},     // the jarl of any other city that falls
    {0x1FA52, 5},
};

// What a boss has lost, as a share of their whole health. How much health that is depends on the level of each player.
struct BossWound
{
    [[nodiscard]] constexpr bool Valid() const noexcept { return Fight < std::size(kBossFights) && Share > 0.f && Share <= 1.f; }
    bool operator==(const BossWound&) const noexcept = default;

    uint8_t Fight{};
    float Share{};
};

// The health of this player's own boss, from nothing to one
struct BossHealth
{
    static constexpr float kScratch = 0.005f;

    uint32_t Body{};
    float Left{};

    // The share that was lost since the last look. Scratches add up until they are worth a message.
    [[nodiscard]] constexpr float Look(uint32_t aBody, float aLeft) noexcept
    {
        const float lost = aBody == Body ? Left - aLeft : 0.f;
        if (lost > 0.f && lost < kScratch)
            return 0.f;
        Body = aBody;
        Left = aLeft;
        return std::max(lost, 0.f);
    }

    // The health that a partner's blow leaves. The last blow stays with this player, so one point is always left, as when the
    // quest's own script wounds the boss. The next look must not take this for a blow of this player.
    [[nodiscard]] constexpr float Take(float aHealth, float aMost, float aShare) noexcept
    {
        const float left = std::max(aHealth - aMost * aShare, std::min(aHealth, 1.f));
        Left -= (aHealth - left) / aMost;
        return left;
    }
};
}
