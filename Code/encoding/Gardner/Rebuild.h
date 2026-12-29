#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>

// Two games roll the same leveled enemy as different people. The game that only shows them takes over the owner's one, and for
// that it has to switch them off for a moment.
namespace Gardner
{
// Whether somebody of one race can follow somebody of the other race. A copy drops everything it hears of a body that moves in another
// way. These races share the human one, whoever they are. Of all others, and of those that a mod adds, only the same one is certain.
[[nodiscard]] constexpr bool MovesAlike(uint32_t aRace, uint32_t aOther) noexcept
{
    // The ten races of the player, and the same ten as vampires
    constexpr uint32_t cPeople[] = {0x13740, 0x13741, 0x13742, 0x13743, 0x13744, 0x13745, 0x13746, 0x13747, 0x13748, 0x13749,
                                    0x88794, 0x8883A, 0x8883C, 0x8883D, 0x88840, 0x88844, 0x88845, 0x88846, 0x88884, 0xA82B9};
    const auto person = [&](uint32_t aRaceId) { return std::binary_search(std::begin(cPeople), std::end(cPeople), aRaceId); };
    return aRace && (aRace == aOther || (person(aRace) && person(aOther)));
}
}
