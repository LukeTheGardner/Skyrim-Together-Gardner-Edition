#pragma once

#include <Gardner/InventoryPolicy.h>
#include <algorithm>
#include <chrono>

namespace Gardner
{
// What the owner's one holds, for a copy that only this session has put here. It counts along with the server, so the body can be
// filled at any time after the death, and nothing ever gets into it a second time.
struct OwnersThings
{
    Inventory Content;
    std::chrono::steady_clock::time_point Due{};
    const char* Why{"it has only just died"}; // for the log, while nobody can search the body
    uint8_t Tries{};
    bool Settled{}; // The dead body holds them.
    bool Own{};     // This player has put something in. Nothing is taken out any more.
    bool Open{};    // Somebody could search the dead body before, and may be doing so.

    static constexpr uint8_t MostTries = 20;
    // Whether the body can still get them. What a living copy holds is not all of it, because some things only come with the death.
    bool Soon() const noexcept { return !Content.LocalOnly && Tries < MostTries; }

    // This player reaches into the body.
    void Move(const Inventory::Entry& acItem) noexcept
    {
        Own |= acItem.Count > 0;
        auto id = acItem.BaseId;
        if (acItem.Count < 0 && Content.GetEntryById(id))
            Hold(id, int64_t{Content.GetEntryCountById(id)} + acItem.Count);
    }
    // Somebody else has changed the owner's one. The server says how many there were, and that settles whatever went past this game.
    void Follow(const Inventory::Entry& acItem, const uint32_t aBefore) noexcept { Hold(acItem.BaseId, int64_t{aBefore} + acItem.Count); }
    // The server has turned down a take of this player, and by now it is known how many there are.
    void Set(const GameId& acId, const int64_t aCount) noexcept { Hold(acId, aCount); }
    // Some things only come into being with the death.
    void Die(const Inventory& acMore) noexcept
    {
        for (const auto& item : acMore.Entries)
            if (auto id = item.BaseId; !Content.GetEntryById(id))
                Hold(id, item.Count);
        Refill();
    }
    void Refill() noexcept
    {
        Open |= Settled;
        Settled = false;
        Tries = 0;
        Due = {};
    }

private:
    void Hold(const GameId& acId, const int64_t aCount) noexcept
    {
        const auto it = std::find_if(Content.Entries.begin(), Content.Entries.end(), [&](const auto& acEntry) { return acEntry.BaseId == acId; });
        if (aCount <= 0 || aCount > kStackLimit || Content.LocalOnly)
        {
            if (it != Content.Entries.end())
                Content.Entries.erase(it);
            return;
        }
        auto& entry = it != Content.Entries.end() ? *it : Content.Entries.emplace_back();
        entry.BaseId = acId;
        entry.Count = static_cast<int32_t>(aCount);
    }
};
}
