#pragma once

#include <cstdint>
#include <cmath>

namespace Gardner
{
// A dead animal can return a transient live sample as its 3D unloads.
// Preserve genuine resurrection once the owner sees stable positive health.
struct Revival
{
    uint8_t Samples{};
    bool Confirm(bool aReady, float aHealth) noexcept
    {
        if (!aReady || !std::isfinite(aHealth) || aHealth <= 0.f)
        {
            Samples = 0;
            return false;
        }
        if (++Samples < 3)
            return false;
        Samples = 0;
        return true;
    }
};

// For an unsummoned temporary encounter, wait through a short streaming
// gap before reporting that the SAME actor has returned to life.
struct TemporaryRevival
{
    uint64_t Since{}, Last{};

    bool Confirm(uint64_t aNow, bool aReady, float aHealth) noexcept
    {
        if (!aNow || !aReady || !std::isfinite(aHealth) || aHealth <= 0.f)
        {
            *this = {};
            return false;
        }
        if (!Last || aNow < Last || aNow - Last > 650)
            Since = aNow;
        Last = aNow;
        return aNow - Since >= 1500;
    }
};

// Initial association is not a live death notification. Two saves can disagree legitimately.
// A conflict leaves this placed reference independent until a new observation after unloading.
// Two saves can also need the same NPC at the same time. Then each has its own until one is done.
enum class Encounter : uint8_t { Shared, LocalDeath, EarlierDeath, Hidden, Unresolved, PreexistingTemporary, Apart };

[[nodiscard]] inline Encounter FirstAssociation(bool aDisabled, bool aDeleted, bool aLocalDead, bool aSharedDead,
                                                bool aHealthKnown, float aHealth, bool aDiedInSession = false,
                                                bool aOrdinaryLeveledActor = false) noexcept
{
    if (aDisabled || aDeleted)
        return Encounter::Hidden;
    // Only a live transition reported by the current simulation owner can supersede
    // a fresh local roll. Never resurrect local history or count arrival as a kill.
    if (!aLocalDead && aSharedDead && aDiedInSession && aOrdinaryLeveledActor && aHealthKnown && aHealth == 0.f)
        return Encounter::Shared;
    if (aLocalDead != aSharedDead)
        return aLocalDead ? Encounter::LocalDeath : Encounter::EarlierDeath;
    if (aHealthKnown && (!std::isfinite(aHealth) || (!aSharedDead && aHealth <= 0.f)))
        return Encounter::Unresolved;
    return Encounter::Shared;
}

// Polling runs every 250 ms. The last observation can arrive when the
// actor is leaving and the server is about to transfer or retire it.
[[nodiscard]] constexpr bool ReportDepartingKill(bool aOwner, uint32_t aEpoch, bool aAlreadyDead, bool aLeftDead) noexcept
{
    return aOwner && aEpoch && !aAlreadyDead && aLeftDead;
}

[[nodiscard]] constexpr bool ReplicaMayBeDeleted(uint32_t aRefId, uint32_t aCreatedHere) noexcept
{
    return aRefId >= 0xff000000u && aRefId == aCreatedHere;
}

[[nodiscard]] constexpr bool MayApplyHealth(bool aOwner, float aRemaining) noexcept
{
    return aOwner || aRemaining > 0.f;
}

// Range removal and retirement are different. Only retirement can make a loaded actor unassigned.
[[nodiscard]] constexpr bool Rediscover(bool aRetired, bool aLoaded, bool aPlayer, bool aConflicted) noexcept
{
    return aRetired && aLoaded && !aPlayer && !aConflicted;
}
}
