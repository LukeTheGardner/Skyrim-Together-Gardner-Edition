#pragma once

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <optional>

namespace Gardner
{
// How a change of several stacks has ended, see ChangeTogether in GeneratedLoot.h
enum class Swap : uint8_t
{
    Kept, // everything lies there as before
    Done,
    Half // some of it has changed, and the game refused the way back too
};

// What lies between two rolls would give a player something of both. So nobody opens it while the change is tried again. That ends
// after a few seconds, because a body that never opens would be worse.
struct HalfSwap
{
    using Clock = std::chrono::steady_clock;
    static constexpr auto kShut = std::chrono::seconds{5};
    static constexpr auto kPause = std::chrono::milliseconds{250};

    // Which change got stuck: the few things of a death, the purse and the potions, or the whole roll. The later one covers more.
    enum class By : uint8_t
    {
        Death,
        Spoils,
        Roll
    };

    std::optional<Clock::time_point> Since;
    By Who{};
    Clock::time_point Next{}, Seen{};

    // One that was kept as it was is still between the two if it was before. Only the change that got stuck can settle that, or a whole
    // roll. All others don't look at everything that lies there.
    void Note(Swap aResult, Clock::time_point aNow, By aBy) noexcept
    {
        if (aResult == Swap::Done && (aBy == Who || aBy == By::Roll))
            Since.reset();
        else if (aResult == Swap::Half)
        {
            Who = Since ? std::max(Who, aBy) : aBy;
            if (!Since)
                Since = aNow;
        }
        Next = aNow + kPause;
    }
    [[nodiscard]] bool Shut(Clock::time_point aNow) const noexcept { return Since && aNow - *Since < kShut; }
    [[nodiscard]] bool Shut(Clock::time_point aNow, By aBy) const noexcept { return Shut(aNow) && Who == aBy; }
    // Nothing changes while a menu is open, and nobody can open this one from there. That time doesn't count.
    void Look(Clock::time_point aNow, bool aMenu) noexcept
    {
        if (aMenu && Since && Shut(Seen))
            *Since += aNow - std::max(Seen, *Since);
        Seen = aNow;
    }
};
}
