#pragma once

#include <cstdint>

namespace Gardner
{
// Only one client simulates an NPC. Its combat target and detection never cross the wire, so
// moving an NPC between clients during a fight ends that fight for the player who is in it.
// Some creatures may never report a drawn weapon. A player's accepted hit counts for a while too.
inline constexpr uint64_t kStruckRecently = 10000;

[[nodiscard]] constexpr bool InFight(bool aDead, bool aDrawn, uint64_t aStruckAt, uint64_t aNow) noexcept
{
    return !aDead && (aDrawn || (aStruckAt && aNow >= aStruckAt && aNow - aStruckAt < kStruckRecently));
}

// A fight goes to the partner while this player looks at the map or loads. For this long
// afterwards it is still this player's own.
[[nodiscard]] constexpr bool OwnFight(uint64_t aLeftAt, uint64_t aNow) noexcept
{
    return aLeftAt && aNow >= aLeftAt && aNow - aLeftAt < 60000;
}

// A partner's game lets go of an actor, and this player's own one goes on from its copy. What the copy remembers of a fight
// with this player is theirs if they struck it or were in that fight before, or if it had a weapon out at the partner's and
// is an enemy in this save as well. Any other real enemy attacks again on sight.
[[nodiscard]] constexpr bool FightsOn(bool aDrawn, bool aEnemy, uint64_t aStruckAt, uint64_t aLeftAt, uint64_t aNow) noexcept
{
    return InFight(false, aDrawn && aEnemy, aStruckAt, aNow) || OwnFight(aLeftAt, aNow);
}

// Whether a player's world runs, as far as the server can tell from their movement. A load, a hang or a crash stops
// everything that client simulates while its link stays up. An open map or book does too, but then the client says so.
struct Motion
{
    uint64_t LiveAt{}; // the last movement from a running world, or the first one at all, or when they came, zero before that
    uint64_t Stamp{};  // the client's own time of its newest movement
    bool Paused{};

    constexpr void See(uint64_t aStamp, bool aPaused, uint64_t aNow) noexcept
    {
        if (aStamp < Stamp && Stamp - aStamp < 1000)
            return; // overtaken on the way, a bigger step back is a clock that was set
        Stamp = aStamp;
        Paused = aPaused;
        // Whoever connects and opens the map at once has not shown a running world yet.
        if (!aPaused || !LiveAt)
            LiveAt = aNow;
    }

    [[nodiscard]] constexpr bool Silent(uint64_t aNow) const noexcept
    {
        return LiveAt && aNow > LiveAt && aNow - LiveAt > (Paused ? 500u : 2500u);
    }

    // Whoever has just come and not moved yet has asked for nobody either, and would turn down everybody.
    [[nodiscard]] constexpr bool Playing(uint64_t aNow) const noexcept
    {
        return Stamp && !Paused && aNow >= LiveAt && aNow - LiveAt <= 1000;
    }
};

// Every handover starts a new turn. Zero is no turn at all.
[[nodiscard]] constexpr uint32_t NextEpoch(uint32_t aEpoch) noexcept
{
    return aEpoch + 1 ? aEpoch + 1 : 1;
}

// A player who only fell silent may have struck or killed the NPC meanwhile. That news arrives after the
// handover and still names the turn that was taken away.
[[nodiscard]] constexpr bool LateNews(uint32_t aEpoch, uint32_t aTakenEpoch, uint32_t aCurrentEpoch, uint64_t aTakenAt, uint64_t aNow) noexcept
{
    return aTakenEpoch && aEpoch >= aTakenEpoch && aEpoch < aCurrentEpoch && aNow >= aTakenAt && aNow - aTakenAt < 60000;
}

// A client turns an NPC down while its model is still loading. That answer keeps the NPC from
// bouncing between two such clients. A moment later the model may be there.
[[nodiscard]] constexpr bool RefusalCounts(uint64_t aRefusedAt, uint64_t aNow) noexcept
{
    return aNow < aRefusedAt + 2000;
}

// A client that goes on with an NPC of its own has nobody to give the shared one to. It asks for them as soon as the two can
// meet, so there is no use in offering them every two seconds. A question that crosses the answer is easily forgotten, so
// this does not count forever.
[[nodiscard]] constexpr bool HasNone(uint64_t aToldAt, uint64_t aNow) noexcept
{
    return aNow < aToldAt + 60000;
}
}
