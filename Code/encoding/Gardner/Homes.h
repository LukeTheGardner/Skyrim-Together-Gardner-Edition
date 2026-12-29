#pragma once

#include <cstdint>

namespace Gardner
{
// What belongs to one player's home is theirs alone. The game marks most homes with an encounter zone that never fills them
// again. The three homesteads of Hearthfire don't have it. That file is always the fourth one, so its numbers never change.
[[nodiscard]] constexpr bool HomesteadRoom(uint32_t aCell) noexcept
{
    switch (aCell)
    {
    case 0x3002FEC: case 0x3004849: // Lakeview Manor and its cellar
    case 0x3011CB3: case 0x3015154: // Windstad Manor
    case 0x3016A56: case 0x3016A55: // Heljarchen Hall
        return true;
    default: return false;
    }
}

// The homes that the cities sell. Their doors want the owner's key on the inside as well, so nobody else gets out on foot.
struct TownHome
{
    uint32_t Cell, Key;
};
inline constexpr TownHome kTownHomes[] = {
    {0x165A8, 0x93B08}, // Breezehome
    {0x16A06, 0xA7B37}, // Proudspire Manor
    {0x16BDD, 0xA7B36}, // Honeyside
    {0x16DFA, 0x94391}, // Vlindrel Hall
    {0x16778, 0x21679}, // Hjerim
};
// The key that opens the way out of such a home, nothing for any other place.
[[nodiscard]] constexpr uint32_t TownHomeKey(uint32_t aCell) noexcept
{
    for (const auto& home : kTownHomes)
        if (home.Cell == aCell)
            return home.Key;
    return 0;
}

// Chests, satchels and beehives that Hearthfire puts outdoors beside a homestead, by their kind. Those with building materials
// hold the same in every save, so the first player to take the iron would have emptied both.
[[nodiscard]] constexpr bool HomesteadChest(uint32_t aBase) noexcept
{
    switch (aBase)
    {
    case 0x3003055: case 0x3008370: case 0x3008372: case 0x3008374: case 0x3012A54: return true;
    default: return false;
    }
}

// A mannequin is a person to the game, and what it wears lies in its bag. Two empty ones would share it.
[[nodiscard]] constexpr bool Mannequin(uint32_t aRecord) noexcept
{
    return aRecord == 0x89A85 || aRecord == 0x3008B32 || aRecord == 0x3015D5D;
}
template <class Actor> [[nodiscard]] bool IsMannequin(const Actor* apActor) noexcept
{
    return apActor && apActor->baseForm && Mannequin(apActor->baseForm->formID);
}
}
