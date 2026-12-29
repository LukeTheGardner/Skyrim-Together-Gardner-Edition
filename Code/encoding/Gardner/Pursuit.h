#pragma once

#include <cmath>
#include <cstdint>

namespace Gardner
{
// Lives on a LocalComponent so no authority inherits another simulation's
// temporary threat or origin. All ticks are milliseconds.
struct Pursuit
{
    uint32_t Striker{};
    uint32_t Strikes{};
    uint64_t LastStrike{};
    uint64_t LastSwitch{};
    uint64_t Started{};
    uint64_t Retreat{};
    float OriginX{}, OriginY{};
    bool Pending{};
    uint64_t Membership{}, DirectAt{}, CheckAt{};
    uint32_t Expected{};
    uint64_t LossStart{};
    float PartialLoss{};

    void Hit(uint32_t aPlayer, uint64_t aNow, uint64_t aMembership = 0, float aLoss = 0.f) noexcept
    {
        if (!aPlayer || !aNow)
            return;
        const bool same = Striker == aPlayer && aNow >= LastStrike && aNow - LastStrike <= 4000 && Membership == aMembership;
        if (!same)
        {
            DirectAt = CheckAt = 0;
            Expected = 0;
        }
        Membership = aMembership;
        // Split damage may arrive as several small, measured health losses.
        // Anchor to the first sample so a long trickle cannot build contact.
        if (!same || !LossStart || aNow - LossStart > 250)
        {
            LossStart = aNow;
            PartialLoss = 0.f;
        }
        if (aMembership && std::isfinite(aLoss) && aLoss > 0.f)
        {
            if (aLoss >= 1.f - PartialLoss)
            {
                DirectAt = aNow;
                LossStart = 0;
                PartialLoss = 0.f;
            }
            else
                PartialLoss += aLoss;
        }
        Strikes = same ? 2 : 1;
        Striker = aPlayer;
        LastStrike = aNow;
        Pending = true;
        Retreat = 0;
    }

    bool Fresh(uint64_t aNow) const noexcept
    {
        return Pending && Striker && aNow >= LastStrike && aNow - LastStrike <= 1800;
    }

    bool CloseContact(uint64_t aNow, uint64_t aMembership, float aRange) const noexcept
    {
        return Striker && aMembership && Membership == aMembership && DirectAt && aNow >= DirectAt &&
               aNow - DirectAt <= 1800 && std::isfinite(aRange) && aRange >= 0.f && aRange <= 384.f;
    }

    void VerifyTarget(uint64_t aNow) noexcept
    {
        Expected = Striker;
        CheckAt = aNow + 400;
    }

    bool Checking(uint64_t aNow) const noexcept
    {
        return Expected && Expected == Striker && CheckAt && aNow >= CheckAt && aNow - CheckAt <= 900;
    }

    bool PreferStriker(uint64_t aNow, float aRange, float aCurrentRange, bool aNeedsTarget, bool aContact = false) noexcept
    {
        if (!Fresh(aNow) || !std::isfinite(aRange) || aRange < 0.f || aRange > 2048.f ||
            !std::isfinite(aCurrentRange) || aCurrentRange < 0.f)
            return false;
        if (!aNeedsTarget && ((LastSwitch && (aNow < LastSwitch || aNow - LastSwitch < 4000)) ||
            (!aContact && Strikes < 2 && aRange + 192.f >= aCurrentRange)))
            return false;
        Pending = false;
        LastSwitch = aNow;
        Strikes = 0;
        return true;
    }

    bool AbandonChase(uint64_t aNow, float aX, float aY, bool aPursuingPlayer) noexcept
    {
        if (Retreat && (aNow < Retreat || aNow - Retreat >= 10000))
            Retreat = 0;
        if (!aPursuingPlayer || !std::isfinite(aX) || !std::isfinite(aY))
        {
            Started = 0;
            return false;
        }
        if (Retreat)
            return true;
        if (!Started || aNow < Started)
        {
            Started = aNow;
            OriginX = aX;
            OriginY = aY;
            return false;
        }
        const float dx = aX - OriginX, dy = aY - OriginY;
        if (aNow - Started < 16000 || (LastStrike && (aNow < LastStrike || aNow - LastStrike < 12000)) ||
            dx * dx + dy * dy < 6144.f * 6144.f)
            return false;
        Started = 0;
        Retreat = aNow;
        return true;
    }
};
}
