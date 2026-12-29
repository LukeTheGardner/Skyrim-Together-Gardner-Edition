#pragma once

#include <Gardner/GeneratedLootIds.h>

namespace Gardner
{
// Weapons, armor, ammunition, potions and ingredients of the base game that one player can hand
// to another. Mammoth cheese is regular food outside the generated dungeon lists.
inline bool PlainBase(uint32_t aBase) noexcept
{
    return LootIds::Ordinary(aBase) || aBase == 0x669A3;
}
}
