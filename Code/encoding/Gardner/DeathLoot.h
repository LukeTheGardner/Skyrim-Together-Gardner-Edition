#pragma once

#include <Gardner/GeneratedLoot.h>

namespace Gardner
{
// The native add-item hook can precede the owner's death notification.
// A reliable delta may have reached a peer before that body was loaded.
// Repeat only an exact, recent, corroborated stack in the death notification.
// A second delta must never be applied to the server's inventory.
// Every stack of the report is really in the owner's body, so it doesn't matter that the list held here leaves something special out.
// A partial report only has what came with the death, and the receivers have to know that.
struct DeathLoot
{
    struct Change
    {
        GameId Base{};
        int32_t Amount{};
        uint32_t Epoch{};
        uint64_t Tick{};
    };
    Vector<Change> Recent;

    void Observe(const Inventory::Entry& acItem, uint32_t aBefore, uint32_t aEpoch, uint64_t aTick, bool aOwner)
    {
        std::erase_if(Recent, [&](const auto& existing) {
            return existing.Base == acItem.BaseId || existing.Epoch != aEpoch || aTick < existing.Tick || aTick - existing.Tick > 2500;
        });
        if (Recent.size() >= 16 || !OrdinaryRollDelta(acItem))
            return;
        if (acItem.Count < 0 || (aOwner && !aBefore))
            Recent.push_back({acItem.BaseId, acItem.Count, aEpoch, aTick});
    }

    Inventory Confirm(Inventory& aHeld, const Inventory& acReport, uint32_t aEpoch, uint64_t aTick)
    {
        Inventory result;
        auto changes = std::move(Recent);
        Recent.clear();
        if (!ShareableInventory(aHeld) || !ShareableInventory(acReport) || acReport.Entries.size() > 16)
            return result;
        result.Partial = acReport.Partial;
        for (const auto& item : acReport.Entries)
        {
            if (!OrdinaryRollDelta(item) || item.Count < 1)
                continue;
            const auto it = std::find_if(changes.begin(), changes.end(), [&](const auto& recent) {
                return recent.Base == item.BaseId && recent.Epoch == aEpoch &&
                       aTick >= recent.Tick && aTick - recent.Tick <= 2500;
            });
            if (it != changes.end() && it->Amount < 0)
                continue;
            auto id = item.BaseId;
            auto existing = aHeld.GetEntryById(id);
            if (existing)
            {
                if (it != changes.end() && it->Amount == item.Count && *existing == item)
                    result.Entries.push_back(item);
            }
            else if (aHeld.AddOrRemoveEntry(item))
                result.Entries.push_back(item);
        }
        return result;
    }
};
}
