#pragma once

#include <Structs/Factions.h>
#include <cmath>
#include <cstdint>

namespace Gardner
{
inline bool BaseFaction(const Factions& acFactions, uint32_t aFaction) noexcept
{
    // A local removal overrides the base rank.
    const auto id = GameId(0, aFaction);
    bool found = false;
    for (const auto& item : acFactions.NpcFactions)
        if (item.Id == id)
            found = item.Rank >= 0;
    for (const auto& item : acFactions.ExtraFactions)
        if (item.Id == id)
            found = item.Rank >= 0;
    return found;
}

// The game also gives its guard faction to the Companions and to everybody in an Orc stronghold. They look after their own
// people, and whoever plays with them wants them in scenes and talks like anybody else.
inline bool GuardMember(const Factions& acFactions) noexcept
{
    return BaseFaction(acFactions, 0x86EEE) &&  // IsGuardFaction
           !BaseFaction(acFactions, 0x48362) && // CompanionsFaction
           !BaseFaction(acFactions, 0x28713);   // CrimeFactionOrcs
}

inline bool PlayerFollower(const Factions& acFactions) noexcept
{
    return BaseFaction(acFactions, 0x5C84E) || BaseFaction(acFactions, 0x84D1B);
}

// An ordinary patrol or troll can defend itself after actually taking
// nearby player damage even if a remote avatar is missing native hostility.
inline bool PatrolOrTroll(const Factions& acFactions) noexcept
{
    return !PlayerFollower(acFactions) && (BaseFaction(acFactions, 0xB80F7) ||
           BaseFaction(acFactions, 0x39F26) || BaseFaction(acFactions, 0x435A1));
}

struct GuardStrike
{
    uint32_t Epoch{};
    uint64_t At{};

    bool Recent(uint32_t aPrevious, uint64_t aNow, float aDistanceSquared) const noexcept
    {
        return Epoch && Epoch == aPrevious && At && aNow >= At && aNow - At <= 3000 &&
               std::isfinite(aDistanceSquared) && aDistanceSquared >= 0.f && aDistanceSquared <= 384.f * 384.f;
    }
};

// A guard that stops fighting walks up for the arrest. Only its owner's game knows the crime.
[[nodiscard]] constexpr bool Arresting(uint64_t aSheathedAt, uint64_t aNow) noexcept
{
    return aSheathedAt && aNow >= aSheathedAt && aNow - aSheathedAt < 90000;
}

struct GuardEncounter
{
    uint64_t Membership{};
    uint64_t Started{};

    bool Active(uint64_t aMembership, uint64_t aNow, bool aDrawn) const noexcept
    {
        return Membership && Membership == aMembership && aNow >= Started &&
               aNow - Started < (aDrawn ? 60000u : 8000u);
    }
};
}
