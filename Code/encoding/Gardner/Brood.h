#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>

namespace Gardner
{
// A Wispmother makes two shades of herself and a Seeker up to three mirror images. A script on their own body does it, and that
// script runs on a copy as well. So every game of a party would make its own ones and show them to all the others. The Wispmother's
// script also makes two more each time a fight begins again while she is wounded. Alone that hardly happens. With several players
// a fight pauses for every defeat and every change of the target.
struct Brood
{
    size_t Most{}; // so many are alive at once
    const uint32_t* First{};
    size_t Count{};

    [[nodiscard]] constexpr explicit operator bool() const noexcept { return Most != 0; }
    [[nodiscard]] constexpr bool MadeBy(uint32_t aRecord) const noexcept { return std::find(First, First + Count, aRecord) != First + Count; }
};

// Two spells and scripts of the game's own data name these. The first list has everybody with the ability "AbWisp": Wispmothers, the
// Pale Lady and Potema's spirit. The second one has every Seeker with one of the two mirror scripts. Most of them stand in the world
// under a record that rolls another one from a list, and only the first of the two is named here.
inline constexpr uint32_t kWispmothers[] = {0x23ABD, 0x26C52, 0xD37F4};
inline constexpr uint32_t kSeekers[] = {0x401DCBA, 0x4028E7F, 0x4028E83, 0x4028E88, 0x4030C8D, 0x4034AA5, 0x4038FCA, 0x403D3B2};

[[nodiscard]] constexpr Brood BroodOf(uint32_t aRecord) noexcept
{
    switch (aRecord)
    {
    case 0xF1181: return {2, kWispmothers, std::size(kWispmothers)};
    case 0x4028E82: case 0x402856B: case 0x4028E86: return {3, kSeekers, std::size(kSeekers)};
    default: return {};
    }
}

// Only the game that runs the mother makes them, and never more than she would have alone.
[[nodiscard]] constexpr bool TooMany(const Brood& acBrood, bool aMotherIsCopy, size_t aAlive) noexcept
{
    return aMotherIsCopy || aAlive >= acBrood.Most;
}
}
