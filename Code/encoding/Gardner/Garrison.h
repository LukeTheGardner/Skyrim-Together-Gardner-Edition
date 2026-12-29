#pragma once

#include <cstdint>

namespace Gardner
{
// The civil war can stand differently in two saves of a party. A town then has the guards of one side here and those of the
// other side in the partner's game. They are different people in the same places, and their factions are enemies.
enum class WarSide : uint8_t
{
    None,
    Imperial,
    Sons
};

// aBelongs says whether somebody is in a faction. Nobody in the game's data is in both, so whoever is has a story of their own.
template <class Belongs> [[nodiscard]] constexpr WarSide SideOf(const Belongs& aBelongs) noexcept
{
    const bool imperial = aBelongs(0x1C9FCu); // CWImperialFactionNPC
    const bool sons = aBelongs(0x1C9FDu);     // CWSonsFactionNPC
    if (imperial == sons)
        return WarSide::None;
    return imperial ? WarSide::Imperial : WarSide::Sons;
}

// Three Stormcloaks who help with the rescue from Fort Neugrad. The mission switches them on, but it leaves the fort's garrison
// as it is, so the garrison can be the same in both saves. Their help is meant for this very fight.
[[nodiscard]] constexpr bool SentByMission(const uint32_t aReference) noexcept
{
    return aReference == 0xD67A0 || aReference == 0xD67A2 || aReference == 0xD67AC;
}
}
