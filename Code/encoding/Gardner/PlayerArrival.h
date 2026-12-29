#pragma once

#include <Gardner/Motion.h>
#include <Gardner/SessionBoundary.h>

namespace Gardner
{
// A previously bound player can lose their process handle without a
// network departure. Only subsequent live movement can request rediscovery.
struct PlayerRediscovery
{
    uint32_t Epoch{};
    uint64_t LostAt{}, AskedAt{};
    SessionBoundary::Stamp Session{};
    unsigned Requests{};

    bool Ask(uint64_t aNow, uint64_t aTick, uint32_t aEpoch, SessionBoundary::Stamp aSession) noexcept
    {
        if (aEpoch != Epoch || !Epoch || aSession != Session || aNow < LostAt || aNow - LostAt > 20000 ||
            aNow - LostAt < 350 || aTick <= LostAt || ClassifySample(aNow, aTick, 0, false) != Sample::Current ||
            Requests >= 2 || (Requests && (aNow < AskedAt || aNow - AskedAt < 3000 || aTick <= AskedAt)))
            return false;
        AskedAt = aNow;
        ++Requests;
        return true;
    }
};

// Only for an unbound remote player. Keep the most recent validated pose
// separate from interpolation, which intentionally plays older points.
struct PlayerArrival
{
    SessionBoundary::Stamp Session{g_boundary.Capture()};
    uint32_t Cell{}, Space{};
    uint64_t Tick{}, LastAttempt{}, SeenAt{}, SettlingSince{}, FirstTick{}, ReportAt{};
    unsigned Attempts{}, Creations{};
    bool Hint{}, Recreated{};

    bool Observe(uint64_t aNow, uint64_t aTick, uint32_t aCell, uint32_t aSpace) noexcept
    {
        // An exterior can have a temporary parent cell. The mapped world
        // and an in-grid position are sufficient there, never indoors.
        if ((!aCell && !aSpace) || ClassifySample(aNow, aTick, Tick, false) != Sample::Current)
            return false;
        if (Space != aSpace || (!aSpace && Cell != aCell))
        {
            Attempts = Creations = 0;
            FirstTick = SettlingSince = 0;
            Recreated = false;
            // Preserve a hint received before the very first pose.
            if (Tick)
                Hint = false;
        }
        if (aNow < SeenAt || aNow - SeenAt > 2000)
            FirstTick = SettlingSince = 0;
        SeenAt = aNow;
        Tick = aTick;
        Cell = aCell;
        Space = aSpace;
        return true;
    }

    bool Nearby(uint64_t aNow, SessionBoundary::Stamp aSession, uint32_t aCell, uint32_t aSpace, bool aInGrid) const noexcept
    {
        // A sender clock can be slightly ahead. Do not keep deferring every
        // frame when another good sample arrives before the previous tick.
        return Session == aSession && Tick && aNow >= SeenAt && aNow - SeenAt <= 2000 &&
               (Tick > aNow ? Tick - aNow <= 1000 : aNow - Tick <= 2000) &&
               Space == aSpace && (Space ? aInGrid : Cell && Cell == aCell);
    }

    bool CanCreate(uint64_t aNow, bool aNearby) noexcept
    {
        if (!aNearby || !Tick)
        {
            FirstTick = SettlingSince = 0;
            return false;
        }
        if (!FirstTick || aNow < SettlingSince)
        {
            FirstTick = Tick;
            SettlingSince = aNow;
            return false;
        }
        // Require two distinct post-announcement samples and a stable frame
        // interval. A stale door announcement alone never creates an actor.
        if (Tick <= FirstTick || aNow - SettlingSince < 150 || Creations >= 3 ||
            (Creations && (aNow < LastAttempt || aNow - LastAttempt < 1000)))
            return false;
        LastAttempt = aNow;
        ++Creations;
        return true;
    }

    bool Ready(uint64_t aNow, SessionBoundary::Stamp aSession, uint32_t aCell, uint32_t aSpace, bool aInGrid) const noexcept
    {
        return Nearby(aNow, aSession, aCell, aSpace, aInGrid) && aNow >= LastAttempt &&
               aNow - LastAttempt >= 1000 && !Spent();
    }

    bool Spent() const noexcept { return Attempts >= (Hint ? 5u : 3u); }

    // An unfinished body may be replaced while another creation is left. The last one
    // always stays, so a slow model can still finish and nothing repeats forever.
    bool CanReplace(uint64_t aNow) const noexcept
    {
        return Creations < 3 && aNow >= LastAttempt && aNow - LastAttempt >= 1000;
    }

    bool TryPlace(uint64_t aNow, bool aLost) noexcept
    {
        if (aLost && Recreated)
            return false;
        Recreated |= aLost;
        LastAttempt = aNow;
        ++Attempts;
        return true;
    }
};
}
