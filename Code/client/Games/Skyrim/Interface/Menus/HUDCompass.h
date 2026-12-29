#pragma once

#include <array>
#include <optional>

// Dots on Skyrim's own compass. They lie on its strip, so they turn, fade and vanish with it.
struct HUDCompass
{
    struct Dot
    {
        float Heading{}; // for this compass, see Gardner::PartyMap::Heading
        bool Faded{};
    };

    // One for each friend. Returns false if this interface has no compass of the kind that Skyrim brings.
    static bool Show(const std::array<std::optional<Dot>, 2>& acDots) noexcept;
};
