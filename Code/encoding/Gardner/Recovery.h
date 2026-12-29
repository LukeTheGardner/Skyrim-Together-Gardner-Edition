#pragma once

#include <array>
#include <cstdint>

namespace Gardner
{
// Both ledgers belong to the local player. Keep the already-cleared case a no-op.
template <class Read, class Clear>
bool ForgiveBounty(Read read, Clear clear) noexcept
{
    const bool violent = read(true) > 0;
    const bool other = read(false) > 0;
    if (violent)
        clear(true);
    if (other)
        clear(false);
    return (violent || other) && read(true) == 0 && read(false) == 0;
}

struct GuardRecovery
{
    uint64_t Start{};
    // Bound this to the actual prior pursuers. A newly met civilian,
    // a replacement dynamic reference or a new victim gets no exemption.
    std::array<uint32_t, 64> Pursuers{};
    uint32_t Count{};

    void Remember(uint32_t aRef) noexcept
    {
        if (aRef && aRef < 0xff000000u && Count < Pursuers.size() && !WasPursuing(aRef))
            Pursuers[Count++] = aRef;
    }

    bool WasPursuing(uint32_t aRef) const noexcept
    {
        for (uint32_t i = 0; i < Count; ++i)
            if (Pursuers[i] == aRef)
                return true;
        return false;
    }

    bool Active(uint64_t aTick) const noexcept { return aTick >= Start && aTick - Start < 8000; }
};

// A copy can hold a fight that its owner never had.
struct ObserverFight
{
    uint64_t CalmSince{};
    uint8_t Ended{};
    uint8_t Again{};
    uint64_t EndedAt{};
    bool With{};

    // True once the owner has kept it calm for a while. A fight with this player gets ten seconds, because the owner may
    // still have to hear of a blow, and ends at most three times per binding. Every end and every new beginning has its own
    // words. Where the game begins a fight with somebody else again at once, it lasts twice as long each time, half a minute at
    // the most, or a group of guards shouts without a pause.
    [[nodiscard]] bool Settle(bool aFighting, bool aWithPlayer, bool aOwnerArmed, bool aStruck, uint64_t aNow) noexcept
    {
        if (!aFighting || aOwnerArmed || aStruck || !aNow || aNow < CalmSince)
        {
            CalmSince = 0;
            return false;
        }
        if (!CalmSince)
        {
            CalmSince = aNow;
            const bool atOnce = EndedAt && aNow >= EndedAt && aNow - EndedAt < 2500;
            Again = !atOnce ? 0 : Again < 4 ? Again + 1 : Again;
        }
        // A long fight with somebody else counts for no more than a short one as soon as it turns to this player.
        if (aWithPlayer && !With && aNow - CalmSince > 2000)
            CalmSince = aNow - 2000;
        With = aWithPlayer;
        if (aNow - CalmSince < (aWithPlayer ? 10000u : 2000u << Again) || (aWithPlayer && Ended >= 3))
            return false;
        CalmSince = 0;
        EndedAt = aNow;
        Ended += aWithPlayer;
        return true;
    }

    // The other side of it. This NPC really goes for this player here, and has done so for a second. Only the server knows
    // whether it has a fight at its owner's. Many hold a weapon there without one, and others fight without a weapon.
    [[nodiscard]] bool Unanswered(bool aHunts, bool aPaused, uint64_t aNow) noexcept
    {
        if (!aHunts || !aNow || aNow < HuntsSince)
            HuntsSince = 0;
        else if (!HuntsSince || aPaused)
            HuntsSince = aNow;
        return HuntsSince && aNow - HuntsSince >= 1000;
    }

    uint64_t HuntsSince{};
};

// The body of a copy against the news from its owner
struct CopyWatch
{
    uint64_t BareSince{}, StillSince{}, NextReport{}, NextClaim{};
    float X{}, Y{}, Z{};
    uint8_t Draws{};

    // The owner's one has a weapon in hand and this body has none, although it has been told twice by now. Its graph ignores
    // every blow like that, so the figure stands there while it fights at the owner's. It is told again a few times, further
    // and further apart.
    [[nodiscard]] bool DrawAgain(bool aOwnerArmed, bool aArmed, uint64_t aNow) noexcept
    {
        if (!aOwnerArmed)
            Draws = 0;
        if (!aOwnerArmed || aArmed || aNow < BareSince)
            BareSince = 0;
        else if (!BareSince)
            BareSince = aNow;
        if (!BareSince || Draws >= 3 || aNow - BareSince < (4000ull << Draws))
            return false;
        ++Draws;
        BareSince = aNow;
        return true;
    }

    // For how long it has not left the spot
    [[nodiscard]] uint64_t Stands(float aX, float aY, float aZ, uint64_t aNow) noexcept
    {
        const float x = aX - X, y = aY - Y, z = aZ - Z;
        if (!StillSince || aNow < StillSince || x * x + y * y + z * z > 256.f)
        {
            StillSince = aNow;
            X = aX;
            Y = aY;
            Z = aZ;
        }
        return aNow - StillSince;
    }
};
}
