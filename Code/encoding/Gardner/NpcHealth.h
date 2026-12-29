#pragma once

#include <Gardner/Combat.h>
#include <Gardner/SessionBoundary.h>

namespace Gardner
{
// No death or revival is encoded in a posture report.
enum class NpcCondition : uint8_t { Unknown, Down, Standing };

inline NpcCondition ValidCondition(NpcCondition aState, float aHealth) noexcept
{
    if (!std::isfinite(aHealth))
        return NpcCondition::Unknown;
    if (aState == NpcCondition::Down || (aState == NpcCondition::Standing && aHealth > 0.f))
        return aState;
    return NpcCondition::Unknown;
}

// The owner sends a short trail of fresh confirmations even when the exact
// value is unchanged. A sample overtaken by a newer hit is still rejected.
struct VitalPulse
{
    uint64_t Last{}, ActiveUntil{};
    bool WasDown{};

    void Impact(uint64_t aNow) noexcept { ActiveUntil = aNow + 2000; }

    bool Due(uint64_t aNow, bool aDown, bool aEssential) noexcept
    {
        if (!aNow)
            return false;
        if (aNow < Last)
            *this = {};
        const bool changed = WasDown != aDown;
        if (changed)
        {
            WasDown = aDown;
            ActiveUntil = aNow + 3500;
        }
        const bool recent = aNow <= ActiveUntil;
        if (!changed && ((!aDown && !recent && !aEssential) ||
            (Last && aNow - Last < (recent ? 200u : aDown ? 1000u : 2000u))))
            return false;
        Last = aNow;
        return true;
    }
};

// A single positive value cannot lift a fallen actor. Require two current
// standing reports from one simulation, spaced apart even after network jitter.
struct Recovery
{
    uint32_t Epoch{};
    uint64_t DownAt{}, FirstUp{}, Last{};
    bool Confirmed{}, BodyDown{};

    // The local body can fall between two owner samples. Reports from
    // before that fall cannot serve as evidence that it has recovered.
    void TrackBody(bool aDown) noexcept
    {
        if (aDown && !BodyDown)
        {
            FirstUp = 0;
            Confirmed = false;
        }
        BodyDown = aDown;
    }

    bool Holding(uint32_t aEpoch, uint64_t aNow) const noexcept
    {
        return Epoch == aEpoch && DownAt && aNow >= DownAt && aNow - DownAt <= 3000;
    }

    bool Observe(uint32_t aEpoch, uint64_t aNow, NpcCondition aState, float aHealth, bool aLocalDown = false) noexcept
    {
        if (!aEpoch || !aNow || Epoch != aEpoch || aNow < Last || aNow - Last > 3000)
            *this = {};
        if (!aEpoch || !aNow)
            return false;
        TrackBody(aLocalDown);
        Epoch = aEpoch;
        Last = aNow;
        if (ValidCondition(aState, aHealth) != NpcCondition::Standing)
        {
            if (aState == NpcCondition::Down && std::isfinite(aHealth))
                DownAt = aNow;
            FirstUp = 0;
            Confirmed = false;
            return false;
        }
        if (!FirstUp)
            FirstUp = aNow;
        if (aNow - FirstUp >= 150)
        {
            Confirmed = true;
            DownAt = 0;
        }
        return Confirmed;
    }
};

// A fire effect can generate a direct hit every frame. Keep the first sample
// immediate, group only sub-point guest damage to the same actor and preserve
// its sum. Large strikes and non-guest regeneration use their own paths.
struct GuestDamage
{
    uint32_t Epoch{};
    uint64_t Last{};
    SessionBoundary::Stamp Session{};
    double Pending{};

    float Drain(uint32_t aEpoch, uint64_t aNow, SessionBoundary::Stamp aSession, bool aForce = false) noexcept
    {
        if (Epoch != aEpoch || Session != aSession || aNow < Last)
            *this = {};
        if (!Pending || (!aForce && Last && aNow - Last < 100 && Pending > -16.0))
            return 0.f;
        const float result = static_cast<float>(Pending);
        Pending = 0.0;
        Last = aNow;
        return result;
    }

    float Add(uint32_t aEpoch, uint64_t aNow, SessionBoundary::Stamp aSession, float aDelta) noexcept
    {
        if (!aEpoch || !aNow || !ValidDelta(aDelta, true) || aDelta <= -1.f)
            return 0.f;
        if (Epoch != aEpoch || Session != aSession || aNow < Last)
            *this = {};
        Epoch = aEpoch;
        Session = aSession;
        Pending += aDelta;
        return Drain(aEpoch, aNow, aSession);
    }
};
}
