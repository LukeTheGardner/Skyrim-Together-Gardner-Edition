#pragma once

#include <Gardner/SessionBoundary.h>
#include <algorithm>

namespace Gardner
{
// A server hint contains identity only. Discovery takes a fresh sample when
// the local reference becomes usable instead of replaying the old spawn.
struct Arrival
{
    uint32_t Server{}, Epoch{}, Cell{};
    SessionBoundary::Stamp Session{};
    uint64_t Since{}, Next{};
    bool Linked{};
    uint64_t LookedAt{}, AskedAt{};
    uint8_t Asked{};
    uint64_t LeftAt{};

    enum class Check { Drop, Wait, Inspect };
    Check Poll(uint64_t aNow, SessionBoundary::Stamp aSession) noexcept
    {
        if (aSession != Session || !Epoch || !Cell || aNow < Since)
            return Check::Drop;
        // Nobody looks during a loading screen, so that time doesn't count.
        const uint64_t due = std::max(Since, Next);
        if (aNow > due + 1000)
            Since += aNow - due;
        if (!Linked && aNow - Since >= 15000)
            return Check::Drop;
        if (aNow < Next)
            return Check::Wait;
        Next = aNow + 250;
        return Check::Inspect;
    }

    // This player's own one isn't here, so the partner's one is to come as a stand-in. Anybody whose cell may still be
    // loading gets a few seconds for that, and so does the partner's one if this player's own has just gone out of the
    // door. An answer can be missed, so this asks up to three times.
    bool AskStandIn(uint64_t aNow, bool aElsewhere) noexcept
    {
        if (!LookedAt)
            LookedAt = aNow;
        if (Asked >= 3 || aNow < LookedAt + (aElsewhere ? 1000 : 5000) || (LeftAt && aNow < LeftAt + 10000) ||
            (Asked && aNow < AskedAt + 4000))
            return false;
        ++Asked;
        AskedAt = aNow;
        return true;
    }

    bool Accepts(uint32_t aServer, uint32_t aEpoch) const noexcept
    {
        return aEpoch && (aServer != Server || aEpoch >= Epoch);
    }
};
}
