#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Gardner
{
inline constexpr uint32_t kHealth = 24;

// Aggression through Assistance (0..5), Fame and Infamy are local
// disposition, not shared health. Never apply another save's AI settings.
// The same goes for what quests, talks and errands remember about somebody:
// Variable01 to Variable10 (68..77), favors (79..81, 89), bribes and flattery
// (90, 91), what their shop overlooks (93, 94) and WaitingForPlayer (95).
[[nodiscard]] constexpr bool LocalDisposition(uint32_t aValue) noexcept
{
    return aValue <= 5 || aValue == 60 || aValue == 61 || (aValue >= 68 && aValue <= 77) || (aValue >= 79 && aValue <= 81) ||
           (aValue >= 89 && aValue <= 91) || (aValue >= 93 && aValue <= 95);
}

// Health, magicka and stamina are what is left in a fight, so every game hears of them.
[[nodiscard]] constexpr bool Vital(uint32_t aValue) noexcept
{
    return aValue >= kHealth && aValue <= kHealth + 2;
}

// How much of these somebody has at most often depends on the level of the player whose save it is. That save keeps its own
// number, so what the owner's game reports counts as a share. Without the owner's maximum it counts as it is.
[[nodiscard]] inline float OwnShare(float aValue, float aOwnMost, float aOwnersMost) noexcept
{
    const bool known = std::isfinite(aOwnMost) && std::isfinite(aOwnersMost) && aOwnMost > 0.f && aOwnersMost > 0.f;
    return known ? aValue * (aOwnMost / aOwnersMost) : aValue;
}

struct Impact
{
    uint32_t Player{};
    uint64_t Membership{};
    uint32_t Epoch{};
    uint64_t Tick{};
    bool Answered{}; // The owner's game has seen it and says that they are on their knees.
};

[[nodiscard]] inline bool ValidDelta(float aDelta, bool aDirectHit) noexcept
{
    return std::isfinite(aDelta) && aDelta != 0.f && std::abs(aDelta) <= 1000000.f && (!aDirectHit || aDelta < 0.f);
}

// Cache an estimate for late joiners between the owner's absolute updates.
// Never manufacture a value for an actor whose health was not in the snapshot.
[[nodiscard]] inline float HealthAfter(float aHealth, float aDelta, float aCap) noexcept
{
    if (!std::isfinite(aHealth) || !ValidDelta(aDelta, false))
        return aHealth;
    const float value = std::max(0.f, aHealth + aDelta);
    if (aDelta > 0.f && std::isfinite(aCap) && aCap > 0.f)
        return std::min(value, std::max(aHealth, aCap));
    return value;
}
}
