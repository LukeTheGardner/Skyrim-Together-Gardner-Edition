#pragma once

#include <cstdint>
#include <map>

namespace Gardner
{
struct BagItem
{
    int64_t Count{};
    bool Plain{true}; // No owner, quest, name, improvement or other extra data on any copy
    bool Changed{};
};

// A bag is the stock in the player's own record plus changes. Skyrim's record holds starter items, for example
// an iron sword and five of the weakest healing potion. A change alone is never the count and can be negative.
template <class TStock, class TChanges> std::map<uint32_t, BagItem> ReadBag(const TStock* apStock, const TChanges* apChanges) noexcept
{
    std::map<uint32_t, BagItem> items;
    if (!apStock || (apStock->count && !apStock->entries) || !apChanges || !apChanges->entries)
        return {};
    for (uint32_t i = 0; i < apStock->count; ++i)
    {
        const auto* pEntry = apStock->entries[i];
        if (!pEntry)
            return {};
        if (!pEntry->form)
            continue;
        auto& item = items[pEntry->form->formID];
        item.Count += pEntry->count;
        item.Plain = item.Plain && !pEntry->data;
    }
    for (auto* pEntry : *apChanges->entries)
    {
        if (!pEntry || !pEntry->form)
            continue;
        auto& item = items[pEntry->form->formID];
        item.Count += pEntry->count;
        item.Plain = item.Plain && !item.Changed && !pEntry->IsQuestObject();
        item.Changed = true;
        if (pEntry->dataList)
            for (auto* pExtra : *pEntry->dataList)
                item.Plain = item.Plain && !(pExtra && (pExtra->data || pExtra->HasQuestObjectAlias()));
    }
    return items;
}
}
