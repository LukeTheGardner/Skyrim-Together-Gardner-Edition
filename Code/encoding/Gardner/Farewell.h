#pragma once

#include <algorithm>
#include <cstdint>

namespace Gardner
{
// Somebody whom this session has made and who goes away while others may still go for them. Skyrim takes the mind of whoever is deleted
// at once, but a fight ends only with the next look of the game at it. An enemy that weighs a spell in between asks the missing mind
// what it holds, and the game ends right there. So first nobody may go for them any more, and only then they go.
struct Farewell
{
    enum class Step : uint8_t
    {
        Wait,
        Insist, // asking each enemy to stop was not enough
        Go
    };

    static constexpr uint64_t kCalm = 1000, kPatience = 5000, kNever = 30000; // milliseconds
    static constexpr uint32_t kLooks = 10;                                    // a slow game thinks less often

    uint64_t CalmAt{}, FoughtAt{}, AskedAt{};
    uint64_t LookedAt{}, Played{1};
    uint32_t Looks{};

    // Once in every update. Nobody thinks while the game stands still, so that time doesn't count. It can also do so without a single
    // update, behind another window or in a loading screen.
    [[nodiscard]] constexpr Step Look(uint64_t aNow, bool aFought, bool aPaused) noexcept
    {
        Played += LookedAt && aNow > LookedAt ? std::min<uint64_t>(aNow - LookedAt, 250) : 0;
        LookedAt = aNow;
        aNow = Played;
        if (!AskedAt || aPaused)
            AskedAt = aNow;
        if (aPaused || !aFought)
            FoughtAt = 0;
        if (aPaused || aFought)
            Looks = 0;
        if (aPaused)
            return Step::Wait;
        if (aFought)
        {
            if (!FoughtAt)
                FoughtAt = aNow;
            // Whoever has not listened once in all that time does not think at all.
            if (aNow - FoughtAt >= kNever)
                return Step::Go;
            if (aNow - AskedAt < kPatience)
                return Step::Wait;
            AskedAt = aNow;
            return Step::Insist;
        }
        if (!Looks++)
            CalmAt = aNow;
        return Looks > kLooks && aNow - CalmAt >= kCalm ? Step::Go : Step::Wait;
    }
};
}
