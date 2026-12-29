#pragma once

#include <Gardner/GeneratedLootIds.h>
#include <Gardner/HalfSwap.h>
#include <Gardner/InventoryPolicy.h>

namespace Gardner
{
// A new roll may reconcile once. No general assignment of inventory on a placed reference.
inline bool OrdinaryRollDelta(const Inventory::Entry& acChange) noexcept
{
    const auto id = acChange.BaseId.BaseId;
    if (acChange.BaseId.ModId || acChange.IsWorn() || !ShareableItem(acChange, true) ||
        (!LootIds::Ordinary(id) && !LootIds::Material(id)))
        return false;
    const int32_t limit = id == 0xF ? 4096 : 256;
    return acChange.Count >= -limit && acChange.Count <= limit;
}

// Books, scrolls and soul gems in the stock dungeon lists have separate
// identities. Exclude them on both sides without treating an unknown,
// protected or specially modified ordinary item as an absent stack.
inline Inventory TreasureStacks(const Inventory& acRaw) noexcept
{
    if (acRaw.LocalOnly || acRaw.Partial || acRaw.ContainsQuestItems() || acRaw.Entries.size() > kInventoryLimit ||
        acRaw.CurrentMagicEquipment != MagicEquipment{})
        return WithheldInventory();
    Inventory projected;
    for (const auto& item : acRaw.Entries)
    {
        if (item.LocalOnly || item.Count <= 0 || item.IsWorn())
            return WithheldInventory();
        if (!item.BaseId.ModId && LootIds::Personal(item.BaseId.BaseId))
            continue;
        projected.Entries.push_back(item);
    }
    return CommonStacks(projected, false);
}

// Some chests hold a little gold beside the random things.
inline bool AlwaysThere(uint32_t aChest, uint32_t aItem, int32_t aCount) noexcept
{
    return std::any_of(std::begin(LootIds::FixedLoot), std::end(LootIds::FixedLoot), [&](const auto& acFixed)
        { return acFixed.Chest == aChest && acFixed.Item == aItem && acFixed.Count == aCount; });
}

// That gold is there before the game has rolled the rest. Whoever takes it for the whole loot gets the rest a second time.
inline bool NotRolledYet(uint32_t aChest, const Inventory& acLoot) noexcept
{
    const auto fixed = std::count_if(std::begin(LootIds::FixedLoot), std::end(LootIds::FixedLoot), [&](const auto& acFixed) { return acFixed.Chest == aChest; });
    return acLoot.Entries.size() == static_cast<size_t>(fixed) && std::all_of(acLoot.Entries.begin(), acLoot.Entries.end(), [&](const auto& acItem)
        { return !acItem.BaseId.ModId && AlwaysThere(aChest, acItem.BaseId.BaseId, acItem.Count); });
}

// The server keeps the ordinary loot of a dungeon chest, and opening it compares the same.
// So a changed chest leaves out books, scrolls and soul gems like an untouched one does.
inline Inventory ChestStacks(const Inventory& acRaw, bool aTreasure) noexcept
{
    return aTreasure ? TreasureStacks(acRaw) : CommonStacks(acRaw, false);
}

// The loot beside something special that a player stored. Enough to follow what a partner takes, never to align a roll.
inline Inventory LootBesideDeposit(const Inventory& acRaw) noexcept
{
    if (acRaw.LocalOnly || acRaw.ContainsQuestItems())
        return WithheldInventory();
    Inventory loot;
    for (const auto& item : acRaw.Entries)
        if (!item.BaseId.ModId && ShareableItem(item) && (LootIds::Ordinary(item.BaseId.BaseId) || LootIds::Material(item.BaseId.BaseId)))
            loot.Entries.push_back(item);
    return CommonStacks(loot, false);
}

// Add only a previously absent plain stack from a fresh owner kill. Never
// refill a depleted stack, convert a worn copy or rewrite a prior save's body.
inline Inventory FreshDeathItems(const Inventory& acBefore, const Inventory& acAfter) noexcept
{
    Inventory additions;
    if (!ShareableInventory(acBefore) || !ShareableInventory(acAfter) || acBefore.Partial || acAfter.Partial)
        return additions;
    for (const auto& item : acAfter.Entries)
    {
        auto id = item.BaseId;
        if (acBefore.GetEntryById(id) || !OrdinaryRollDelta(item) || item.Count < 1)
            continue;
        if (additions.Entries.size() >= 16)
            return {};
        additions.Entries.push_back(item);
    }
    return additions;
}

// The plain stacks of one list of which another one holds nothing at all. Both may have something special in them, like a dragon or
// a priest with a mask. The same thing in a special copy on either side leaves that one stack out. It is never the whole of a body.
inline Inventory AbsentStacks(const Inventory& acHeld, const Inventory& acMore) noexcept
{
    Inventory absent;
    absent.Partial = true;
    for (const auto& item : acMore.Entries)
    {
        auto id = item.BaseId;
        if (item.Count < 1 || !OrdinaryRollDelta(item) || acHeld.GetEntryById(id) || !UnambiguousStack(acHeld, id, true) ||
            !UnambiguousStack(acMore, id, true))
            continue;
        if (absent.Entries.size() >= 16)
            return {};
        absent.Entries.push_back(item);
    }
    return absent;
}

// What came with the death and still lies there as it came. Whoever dies a second time, for example after a spell has raised them, brings
// nothing again that somebody has taken since.
inline Inventory StillThere(Inventory aDeath, const Inventory& acHeld) noexcept
{
    std::erase_if(aDeath.Entries, [&](const auto& acItem)
    {
        auto id = acItem.BaseId;
        return !UnambiguousStack(acHeld, id, true) || acHeld.GetEntryCountById(id) < acItem.Count;
    });
    return aDeath;
}

inline std::optional<Vector<Inventory::Entry>> GeneratedLootPlan(const Inventory& acCurrent, const Inventory& acTarget, bool aActor) noexcept
{
    auto plan = InventoryPlan(acCurrent, acTarget, aActor);
    if (!plan || plan->empty() || plan->size() > 32)
        return std::nullopt;

    // If the engine refuses a new stack, leave existing treasure in place.
    // Each change is verified before moving on to the next.
    std::stable_partition(plan->begin(), plan->end(), [](const auto& entry) { return entry.Count > 0; });
    Inventory projected = acCurrent;
    for (const auto& change : *plan)
    {
        if (!OrdinaryRollDelta(change) || !projected.AddOrRemoveEntry(change))
            return std::nullopt;
    }
    if (!MatchingContents(projected, acTarget, aActor))
        return std::nullopt;
    return plan;
}

// Changes several plain stacks or none of them. Everything is checked before the first one moves. If the game refuses one after all,
// those that have moved go back, so that nobody finds something between two rolls. What lies there in the end decides, not what the
// game said on the way.
template <class TRead, class TMove> Swap ChangeTogether(const Vector<Inventory::Entry>& acPlan, bool aActor, TRead&& aRead, TMove&& aMove) noexcept
{
    const Inventory before = aRead();
    auto planned = CommonStacks(before, aActor);
    for (const auto& change : acPlan)
        if (change.IsWorn() || !UnambiguousStack(before, change.BaseId) || !planned.AddOrRemoveEntry(change))
            return Swap::Kept;
    for (auto it = acPlan.begin(); it != acPlan.end(); ++it)
    {
        if (aMove(*it))
            continue;
        for (auto moved = std::next(it); moved != acPlan.begin();)
        {
            auto back = *--moved;
            const auto now = aRead();
            // A list that can't be read says nothing about what is left. Whoever took that for nothing would add it a second time.
            if (!UnambiguousStack(now, back.BaseId, aActor))
                continue;
            back.Count = before.GetEntryCountById(back.BaseId) - now.GetEntryCountById(back.BaseId);
            if (back.Count)
                aMove(back);
        }
        const auto after = aRead();
        const bool kept = std::all_of(acPlan.begin(), std::next(it), [&](const auto& acMoved)
        {
            auto id = acMoved.BaseId;
            return UnambiguousStack(after, id, aActor) && after.GetEntryCountById(id) == before.GetEntryCountById(id);
        });
        return kept ? Swap::Kept : Swap::Half;
    }
    return Swap::Done;
}

// Two games roll the purse and the potions of one enemy apart. These are the plain stacks to change here, so that both players find
// the same on the body. Whatever could be hidden behind something special on either side stays as it is.
inline Vector<Inventory::Entry> SpoilsPlan(const Inventory& acCurrent, const Inventory& acTarget) noexcept
{
    Vector<Inventory::Entry> plan;
    if (!ShareableInventory(acCurrent) || !ShareableInventory(acTarget))
        return plan;
    const auto find = [](const Inventory& acSource, const GameId& acId)
    { return std::find_if(acSource.Entries.begin(), acSource.Entries.end(), [&](const auto& acItem) { return acItem.BaseId == acId; }); };
    const auto change = [&](const Inventory::Entry& acItem, const int32_t aCount)
    {
        auto delta = acItem;
        delta.Count = aCount;
        if (aCount && OrdinaryRollDelta(delta))
            plan.push_back(delta);
    };
    for (const auto& item : acTarget.Entries)
    {
        const auto held = find(acCurrent, item.BaseId);
        if (item.IsWorn() || (held == acCurrent.Entries.end() ? acCurrent.Partial : held->IsWorn()))
            continue;
        change(item, item.Count - (held == acCurrent.Entries.end() ? 0 : held->Count));
    }
    if (!acTarget.Partial)
        for (const auto& item : acCurrent.Entries)
            if (!item.IsWorn() && find(acTarget, item.BaseId) == acTarget.Entries.end())
                change(item, -item.Count);
    if (plan.size() > 32)
        plan.clear();
    return plan;
}

// A chest that was in step when this player left may lose what the others took since.
// Nothing is ever added, and any difference from the remembered contents leaves it alone.
inline std::optional<Vector<Inventory::Entry>> MissedWithdrawals(const Inventory& acCurrent, const Inventory& acSeen, const Inventory& acRemote) noexcept
{
    if (!MatchingContents(acCurrent, acSeen, false))
        return std::nullopt;
    auto plan = GeneratedLootPlan(acCurrent, acRemote, false);
    if (!plan || std::any_of(plan->begin(), plan->end(), [](const auto& acItem) { return acItem.Count >= 0; }))
        return std::nullopt;
    return plan;
}
}
