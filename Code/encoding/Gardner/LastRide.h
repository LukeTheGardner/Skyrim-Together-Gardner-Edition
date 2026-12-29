#pragma once

#include <cstdint>

namespace Gardner
{
struct LastRide
{
    uint32_t Horse{}, NetworkId{}, Authority{}, AttackerHandle{}, AttackerForm{};
    uint64_t Began{}, Dismounted{}, LastAttack{}, Pursuit{}, Target{}, NextCheck{};
    bool Ridden{};

    void Observe(bool aMounted, uint64_t aNow) noexcept
    {
        if (aMounted)
        {
            Ridden = true;
            Dismounted = Pursuit = Target = 0;
        }
        else if (Ridden && !Dismounted)
            Dismounted = aNow;
    }

    bool Expired(uint64_t aNow) const noexcept
    {
        return !Horse || !Began || aNow < Began || (!Ridden && aNow - Began > 20000) ||
               (Dismounted && (aNow < Dismounted || aNow - Dismounted > 180000));
    }

    void Struck(uint32_t aAttackerHandle, uint32_t aAttackerForm, uint64_t aNow) noexcept
    {
        AttackerHandle = aAttackerHandle;
        AttackerForm = aAttackerForm;
        LastAttack = aNow;
        Target = Pursuit = 0;
    }

    bool ShouldDisengage(uint64_t aNow, uint32_t aFriendlyTarget, bool aAttackerDead) noexcept
    {
        if (Expired(aNow) || !Dismounted || !Ridden || !LastAttack || aNow < LastAttack || !aFriendlyTarget ||
            !AttackerHandle || !AttackerForm || !aAttackerDead)
        {
            Target = Pursuit = 0;
            return false;
        }
        if (Target != aFriendlyTarget || aNow < Pursuit)
        {
            Target = aFriendlyTarget;
            Pursuit = aNow;
            return false;
        }
        return aNow - Dismounted >= 5000 && aNow - LastAttack >= 5000 && aNow - Pursuit >= 3500;
    }
};
}
