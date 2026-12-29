#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/Inventory.h>
#include <Gardner/NpcHealth.h>
#include <Gardner/Recovery.h>

struct RemoteComponent
{
    RemoteComponent(uint32_t aId, uint32_t aRefId, uint32_t aOwnershipEpoch) noexcept
        : Id(aId)
        , CachedRefId(aRefId)
        , OwnershipEpoch(aOwnershipEpoch)
    {
    }

    uint32_t Id;
    uint32_t CachedRefId;
    uint32_t OwnershipEpoch;
    uint64_t LastHealthSequence{};
    Gardner::Recovery Posture{};
    Gardner::GuestDamage Damage{};
    uint32_t SummonerId{};
    Gardner::ObserverFight Leftover{};
    // What the owner last reported. The stance of the copy follows a little later.
    bool WeaponDrawn{};
    Gardner::CopyWatch Watch{};
    // This player killed the actor just before it changed hands. The new owner has yet to confirm it.
    uint64_t KilledAt{};
    // This save itself let the copy die, for example in a scene.
    uint64_t DiedAt{};
    // What the server knew to be in that body. The rest is loot that only this game rolled.
    Inventory KnownBody{};
};
