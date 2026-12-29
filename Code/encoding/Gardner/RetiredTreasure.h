#pragma once

#include <Gardner/GeneratedLoot.h>
#include <unordered_map>

namespace Gardner
{
// Keep a chest's agreed or depleted roll during travel, only for this server run. Neither
// locks nor deposits, personal stashes, special stacks or players go here.
class RetiredTreasure
{
public:
    static bool Eligible(GameId aRef, GameId aCell, uint32_t aBase, const Inventory& acLoot) noexcept
    {
        return !aRef.ModId && StaticItem(aRef) && aRef.BaseId != 0x14 && aRef.BaseId != 0x39CF1 &&
               aRef.BaseId != 0x3EF03 && StaticItem(aCell) && LootIds::TreasureChest(aBase) &&
               !acLoot.Partial && acLoot.Entries.size() <= 32 && ShareableInventory(acLoot, false) &&
               std::all_of(acLoot.Entries.begin(), acLoot.Entries.end(), OrdinaryRollDelta);
    }

    // An empty first scan can precede generation, and so can one with only what always lies there. Only a checked withdrawal
    // or a restored session record can make an empty treasure roll authoritative.
    static bool Waiting(GameId aRef, GameId aCell, uint32_t aBase, const Inventory& acLoot) noexcept
    {
        return (acLoot.LocalOnly ? acLoot.Entries.empty() : !acLoot.Partial && NotRolledYet(aBase, acLoot)) &&
               Eligible(aRef, aCell, aBase, {});
    }

    static bool Ready(GameId aRef, GameId aCell, uint32_t aBase, const Inventory& acLoot) noexcept
    {
        return !acLoot.Entries.empty() && !NotRolledYet(aBase, acLoot) && Eligible(aRef, aCell, aBase, acLoot);
    }

    void Record(GameId aRef, GameId aCell, GameId aWorld, uint32_t aBase, const Inventory& acLoot) noexcept
    {
        if (Eligible(aRef, aCell, aBase, acLoot) && (m_chests.size() < 512 || m_chests.contains(aRef)))
            m_chests[aRef] = {aCell, aWorld, aBase, acLoot};
    }

    std::optional<Inventory> Take(GameId aRef, GameId aCell, GameId aWorld, uint32_t aBase, const Inventory& acRoll) noexcept
    {
        auto it = m_chests.find(aRef);
        if (it == m_chests.end() || it->second.Cell != aCell || it->second.World != aWorld)
            return std::nullopt;
        const bool same = it->second.Base == aBase && Eligible(aRef, aCell, aBase, acRoll);
        auto prior = std::move(it->second.Loot);
        m_chests.erase(it);
        if (!same || (!MatchingContents(acRoll, prior, false) && !GeneratedLootPlan(acRoll, prior, false)))
            return std::nullopt;
        return prior;
    }

    // A chest somebody already changed cannot offer a fresh roll. Its return must not erase
    // what this session knows about it, or the next player finds it full again.
    std::optional<std::pair<uint32_t, Inventory>> Resume(GameId aRef, GameId aCell, GameId aWorld) noexcept
    {
        auto it = m_chests.find(aRef);
        if (it == m_chests.end() || it->second.Cell != aCell || it->second.World != aWorld)
            return std::nullopt;
        std::pair<uint32_t, Inventory> prior{it->second.Base, std::move(it->second.Loot)};
        m_chests.erase(it);
        return prior;
    }

private:
    struct Chest
    {
        GameId Cell{}, World{};
        uint32_t Base{};
        Inventory Loot{};
    };
    std::unordered_map<GameId, Chest> m_chests;
};
}
