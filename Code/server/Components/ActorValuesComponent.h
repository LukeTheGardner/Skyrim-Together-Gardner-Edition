#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/ActorValues.h>
#include <Gardner/Combat.h>

struct ActorValuesComponent
{
    // Zero if this player has not struck the actor
    uint64_t StruckBy(uint32_t aPlayer) const noexcept
    {
        const auto it = std::find_if(Strikes.begin(), Strikes.end(), [aPlayer](const auto& acStrike) { return acStrike.first == aPlayer; });
        return it != Strikes.end() ? it->second : 0;
    }

    void Struck(uint32_t aPlayer, uint64_t aNow) noexcept
    {
        std::erase_if(Strikes, [aPlayer](const auto& acStrike) { return acStrike.first == aPlayer; });
        Strikes.emplace_back(aPlayer, aNow);
        StruckAt = aNow;
    }

    ActorValues CurrentActorValues{};
    Gardner::Impact LastImpact{};
    uint64_t BroadcastSequence{};
    uint64_t PendingGuestHit{};
    uint64_t StruckAt{};
    // Who has struck the actor, and when for the last time
    Vector<std::pair<uint32_t, uint64_t>> Strikes{};
};
