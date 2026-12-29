#pragma once

#include <TiltedCore/Stl.hpp>
#include <Structs/GameId.h>
#include <cmath>
#include <cstdint>

namespace Gardner
{
// Only the actor's current conversation partner can defer the party leader's
// automatic ownership claim. A release, disconnect or party change invalidates it.
struct Conversation
{
    uint64_t Membership{};
    uint64_t LastLine{};

    bool Active(uint64_t aMembership, uint64_t aNow) const noexcept
    {
        return Membership && Membership == aMembership && aNow >= LastLine && aNow - LastLine < 90000;
    }
};

inline bool InTalkingRange(uint64_t aNow, uint64_t aActorSample, uint64_t aPlayerSample, float aSquaredDistance) noexcept
{
    return aActorSample && aPlayerSample && aActorSample <= aNow && aPlayerSample <= aNow &&
           aNow - aActorSample <= 5000 && aNow - aPlayerSample <= 5000 &&
           std::isfinite(aSquaredDistance) && aSquaredDistance >= 0.f && aSquaredDistance <= 768.f * 768.f;
}

// A running scene may be audible to several clients in the same cell. The one
// that is ahead speaks for the actor, a second client is only its echo. Whoever
// has no such scene would hear everything twice.
struct SceneLine
{
    GameId Scene{};
    uint32_t Phase{};
    uint32_t Sender{};
    uint64_t Received{};

    bool Accept(const GameId& acScene, uint32_t aPhase, uint32_t aSender, uint64_t aNow, uint64_t aMemory = 15000) noexcept
    {
        if (!acScene)
            return true;
        if (Scene == acScene && Phase >= aPhase && Sender != aSender && aNow >= Received && aNow - Received < aMemory)
            return false;
        Scene = acScene;
        Phase = aPhase;
        Sender = aSender;
        Received = aNow;
        return true;
    }
};
}
