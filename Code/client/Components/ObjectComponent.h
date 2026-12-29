#pragma once

#ifndef TP_INTERNAL_COMPONENTS_GUARD
#error Include Components.h instead
#endif

#include <Structs/ObjectData.h>
#include <unordered_set>

// Lifetime is exactly that of the cell binding. Do not retain a game pointer.
struct WaitingForTreasure
{
    ObjectData Request{};
    uint8_t Checks{};
};

struct LinkedTreasure
{
    Inventory Ordinary{};
    // The server still knows this roll as the chest's own. A deposit or an older change ends that.
    bool Kept{};
    // What this player put in without anybody else hearing of it. Only these items are theirs alone, the rest stays common.
    std::unordered_set<GameId> Own{};

    bool Apply(const Inventory::Entry& acChange) noexcept
    {
        Kept = Kept && acChange.Count < 0;
        return Ordinary.AddOrRemoveEntry(acChange);
    }
};

struct ObjectComponent
{
    ObjectComponent(const uint32_t acId)
        : Id(acId)
    {
    }

    uint32_t Id;
};
