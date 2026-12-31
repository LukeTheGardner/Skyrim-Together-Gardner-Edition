#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Messages/CharacterSpawnRequest.h>
#include <Messages/NotifyEquipmentChanges.h>

struct WaitingFor3D
{
    WaitingFor3D(const CharacterSpawnRequest& aSpawnRequest)
        : SpawnRequest(aSpawnRequest)
    {
    }

    CharacterSpawnRequest SpawnRequest{};
    uint64_t PlacedAt{};
    uint8_t PlacementAttempts{};
    bool BodyLost{}; // The game has deleted the body as soon as it was made.
    // Equipment changes relayed before the 3D loaded, replayed after the spawn request's inventory is applied
    Vector<NotifyEquipmentChanges> PendingEquipmentChanges{};
};
