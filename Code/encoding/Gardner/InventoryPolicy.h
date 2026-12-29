#pragma once

#include <Structs/Inventory.h>
#include <algorithm>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace Gardner
{
// The supported subset fits the existing packet budget. Anything larger stays local.
inline constexpr size_t kInventoryLimit = 512;
inline constexpr int32_t kStackLimit = 1000000;

// Requests use an eight-bit object count and a 64 KiB send buffer. Ordinary stacks
// encode no effect arrays, so 768 entries plus 24 object headers fit comfortably.
constexpr bool FlushObjectBatch(size_t aObjects, size_t aEntries, size_t aNext) noexcept
{
    return aObjects && (aObjects >= 24 || aEntries + aNext > 768);
}

inline bool StaticItem(const GameId& acId) noexcept
{
    return acId.ModId <= 65535 && acId.BaseId && acId.BaseId <= 0x00ffffffu;
}

inline bool ValidMagic(const MagicEquipment& acMagic) noexcept
{
    return (!acMagic.LeftHandSpell || StaticItem(acMagic.LeftHandSpell)) &&
           (!acMagic.RightHandSpell || StaticItem(acMagic.RightHandSpell)) &&
           (!acMagic.Shout || StaticItem(acMagic.Shout));
}

// Only ordinary stacks have a stable, reproducible identity for removal. Never approximate
// a named, scripted, poisoned, soul-filled, charged, tempered or custom enchanted copy.
inline bool ShareableItem(const Inventory::Entry& acItem, bool aDelta = false) noexcept
{
    if (!StaticItem(acItem.BaseId) || acItem.Count == 0 || acItem.Count > kStackLimit ||
        acItem.Count < (aDelta ? -kStackLimit : 1))
        return false;

    Inventory::Entry plain{};
    plain.ExtraWorn = acItem.ExtraWorn;
    plain.ExtraWornLeft = acItem.ExtraWornLeft;
    return plain.IsExtraDataEquals(acItem);
}

// How many single things there are. The logs of two games tell by this whether both players found the same.
inline int64_t Pieces(const Inventory& acSource) noexcept
{
    int64_t result = 0;
    for (const auto& entry : acSource.Entries)
        result += entry.Count;
    return result;
}

inline Inventory WithheldInventory() noexcept
{
    Inventory result{};
    result.LocalOnly = true;
    return result;
}

inline bool ShareableInventory(const Inventory& acSource, bool aActor = true) noexcept
{
    if (acSource.LocalOnly || acSource.Entries.size() > kInventoryLimit || !ValidMagic(acSource.CurrentMagicEquipment) ||
        (!aActor && acSource.CurrentMagicEquipment != MagicEquipment{}))
        return false;

    std::unordered_set<GameId> ids;
    for (const auto& entry : acSource.Entries)
        if (!ShareableItem(entry) || (!aActor && entry.IsWorn()) || !ids.emplace(entry.BaseId).second)
            return false;

    return true;
}

// Project only independently identifiable stacks. If one copy is special,
// none of the copies of that same base are safe to adjust by form alone.
// Keep unresolved references and the containers of a quest entirely local.
// Somebody who carries something for a quest only keeps that to themselves.
inline Inventory CommonStacks(const Inventory& acSource, bool aActor = true) noexcept
{
    if (acSource.LocalOnly || acSource.Entries.size() > kInventoryLimit ||
        (!aActor && (acSource.ContainsQuestItems() || acSource.CurrentMagicEquipment != MagicEquipment{})))
        return WithheldInventory();
    Inventory result{};
    if (aActor && ValidMagic(acSource.CurrentMagicEquipment))
        result.CurrentMagicEquipment = acSource.CurrentMagicEquipment;
    std::unordered_set<GameId> seen, skip;
    for (const auto& entry : acSource.Entries)
    {
        if (!seen.insert(entry.BaseId).second || !ShareableItem(entry) || (!aActor && entry.IsWorn()))
            skip.insert(entry.BaseId);
    }
    for (const auto& entry : acSource.Entries)
        if (!skip.contains(entry.BaseId))
            result.Entries.push_back(entry);
    result.Partial = acSource.Partial || !skip.empty();
    return result;
}

inline bool UnambiguousStack(const Inventory& acSource, const GameId& acId, bool aActor = false) noexcept
{
    if (acSource.LocalOnly || (!aActor && acSource.ContainsQuestItems()) || acSource.Entries.size() > kInventoryLimit || !StaticItem(acId))
        return false;
    bool found = false;
    for (const auto& entry : acSource.Entries)
    {
        if (entry.BaseId != acId)
            continue;
        if (found || !ShareableItem(entry))
            return false;
        found = true;
    }
    return true; // A missing stack can receive a new item.
}

// Skyrim can clear a worn flag before the loot event, or keep it on the
// other screen. Only for a corpse, remove from the single corresponding real stack, for example the arrows in its quiver.
inline Inventory::Entry CorpseRemoval(const Inventory& acSource, const Inventory::Entry& acChange, bool aDead) noexcept
{
    if (!aDead || acChange.Count >= 0 || !ShareableItem(acChange, true) ||
        !UnambiguousStack(acSource, acChange.BaseId, true))
        return acChange;
    for (const auto& item : acSource.Entries)
        if (item.BaseId == acChange.BaseId && item.Count >= -acChange.Count)
        {
            auto result = item;
            result.Count = acChange.Count;
            return result;
        }
    return acChange;
}

inline bool CanChangeStack(const Inventory& acSource, const Inventory::Entry& acChange, uint32_t aExpected, bool aActor) noexcept
{
    if (!ShareableItem(acChange, true) || (!aActor && acChange.IsWorn()) || !ShareableInventory(acSource, aActor) || aExpected > kStackLimit)
        return false;

    for (const auto& entry : acSource.Entries)
        if (entry.BaseId == acChange.BaseId)
            return entry.CanBeMerged(acChange) && entry.Count == static_cast<int32_t>(aExpected) &&
                   entry.Count + acChange.Count >= 0 && entry.Count + acChange.Count <= kStackLimit;
    return aExpected == 0 && acChange.Count > 0 && acSource.Entries.size() < kInventoryLimit;
}

// The server's list of somebody whose model is still loading follows every change of the server. The message holds the stack as it
// looks there, so an arrow that leaves a quiver counts, although the message that it was put on still waits.
inline bool FollowServer(Inventory& arList, const Inventory::Entry& acChange, uint32_t aBefore) noexcept
{
    const int64_t count = int64_t{aBefore} + acChange.Count;
    if (arList.LocalOnly || !ShareableItem(acChange, true) || count > kStackLimit)
        return false;
    std::erase_if(arList.Entries, [&](const auto& acItem) { return acItem.BaseId == acChange.BaseId; });
    if (count <= 0)
        return true;
    if (arList.Entries.size() >= kInventoryLimit)
        return false;
    auto& entry = arList.Entries.emplace_back(acChange);
    entry.Count = static_cast<int32_t>(count);
    return true;
}

inline bool MatchingContents(const Inventory& acFirst, const Inventory& acSecond, bool aActor) noexcept
{
    return ShareableInventory(acFirst, aActor) && ShareableInventory(acSecond, aActor) &&
           acFirst.Entries.size() == acSecond.Entries.size() &&
           std::is_permutation(acFirst.Entries.begin(), acFirst.Entries.end(), acSecond.Entries.begin());
}

// Menu-level fallback for a native take that bypassed the per-item hook.
// Do not infer additions, withdrawals of special copies, or a second debit
// for any stack already observed on this client or on the wire.
inline Vector<Inventory::Entry> MissedTakes(const Inventory& acBefore, const Inventory& acAfter,
                                            const std::unordered_set<GameId>& acObserved, bool aCorpse) noexcept
{
    Vector<Inventory::Entry> result;
    if (!ShareableInventory(acBefore, aCorpse) || acAfter.LocalOnly || acAfter.ContainsQuestItems() || acAfter.Partial)
        return result;
    for (const auto& prior : acBefore.Entries)
    {
        auto id = prior.BaseId;
        if (acObserved.contains(id) || !UnambiguousStack(acAfter, id))
            continue;
        const int32_t remaining = acAfter.GetEntryCountById(id);
        if (remaining < 0 || remaining >= prior.Count || (prior.IsWorn() && prior.Count != 1))
            continue;
        auto change = prior;
        change.Count = remaining - prior.Count;
        if (CanChangeStack(acBefore, change, prior.Count, aCorpse))
            result.push_back(change);
        if (result.size() >= 64)
            break;
    }
    return result;
}

// Whether this player has what is missing. Just as much of it has come into the bag since the menu was opened.
inline bool CameIntoBag(const std::unordered_map<GameId, int32_t>& acBefore, const std::optional<int32_t> acNow, const Inventory::Entry& acTake) noexcept
{
    const auto before = acBefore.find(acTake.BaseId);
    return acNow && before != acBefore.end() && int64_t{*acNow} - before->second == -int64_t{acTake.Count};
}

// What a quest gives a player to wear or fetch, by the game's own data. None of these has a script, so a plain copy on an avatar
// does nothing. Others stay hidden.
inline bool QuestClothes(const GameId& acId) noexcept
{
    // Clothes and boots for the embassy, the outfit for the court, the Jagged Crown, the Helm of Winterhold, Forgemaster's Fingers
    constexpr uint32_t cIds[] = {0xE40DF, 0xE40DE, 0xE9EB5, 0xDA750, 0x940D5, 0xC3CE6};
    return !acId.ModId && std::find(std::begin(cIds), std::end(cIds), acId.BaseId) != std::end(cIds);
}

// A remote player is a visual stand-in. Its gear must never be used as a copy of the player's bag.
// What can't be shown is left out. It never hides anything else.
inline Inventory DisplayEquipment(const Inventory& acSource) noexcept
{
    if (acSource.LocalOnly)
        return WithheldInventory();

    Inventory result{};
    const auto& magic = acSource.CurrentMagicEquipment;
    if (StaticItem(magic.LeftHandSpell))
        result.CurrentMagicEquipment.LeftHandSpell = magic.LeftHandSpell;
    if (StaticItem(magic.RightHandSpell))
        result.CurrentMagicEquipment.RightHandSpell = magic.RightHandSpell;
    if (StaticItem(magic.Shout))
        result.CurrentMagicEquipment.Shout = magic.Shout;
    // The amulet from Saarthal starts a scene of its quest, no matter who puts it on. An avatar would do that to a player who is
    // in the middle of it, long after its own player is done. No other armor or weapon of the game reaches beyond its wearer.
    const GameId amulet(0, 0x233D0);
    for (const auto& entry : acSource.Entries)
    {
        // Only the plain piece goes out, so a custom name or temper is no reason to look undressed.
        if (!entry.IsWorn() || (entry.IsQuestItem && !QuestClothes(entry.BaseId)) || !StaticItem(entry.BaseId) ||
            entry.BaseId == amulet || entry.BaseId == GameId(0, 0xf) || entry.Count <= 0 || entry.Count > kStackLimit)
            continue;

        const auto existing = std::find_if(result.Entries.begin(), result.Entries.end(), [&entry](const auto& acOther) { return entry.BaseId == acOther.BaseId; });
        if (existing != result.Entries.end())
        {
            if ((entry.ExtraWorn && !existing->ExtraWorn) || (entry.ExtraWornLeft && !existing->ExtraWornLeft))
                existing->Count = 2;
            existing->ExtraWorn |= entry.ExtraWorn;
            existing->ExtraWornLeft |= entry.ExtraWornLeft;
            continue;
        }
        if (result.Entries.size() >= 64)
            continue;
        auto& visual = result.Entries.emplace_back();
        visual.BaseId = entry.BaseId;
        // Two equal weapons, one in each hand, count as two. A two-handed one has both marks too, but it is only one.
        visual.Count = entry.ExtraWorn && entry.ExtraWornLeft ? std::min(entry.Count, 2) : 1;
        visual.ExtraWorn = entry.ExtraWorn;
        visual.ExtraWornLeft = entry.ExtraWornLeft;
    }
    return result;
}

// Only the disposable on-screen copy of a remote player uses this plan.
// Keep each requested piece independent. Never remove and recreate a held
// item just to change its hand or worn state.
struct AvatarChanges
{
    Vector<Inventory::Entry> Remove, Add, Equip;
};

inline std::optional<AvatarChanges> AvatarPlan(const Inventory& acCurrent, const Inventory& acTarget) noexcept
{
    if (acCurrent.LocalOnly || acCurrent.Partial || acCurrent.Entries.size() > kInventoryLimit ||
        !ShareableInventory(acTarget) || acTarget != DisplayEquipment(acTarget))
        return std::nullopt;

    AvatarChanges plan;
    std::unordered_set<GameId> seen, skip;
    for (const auto& held : acCurrent.Entries)
        if (!seen.insert(held.BaseId).second || !ShareableItem(held) || held.Count != 1)
            skip.insert(held.BaseId);

    for (const auto& held : acCurrent.Entries)
    {
        if (skip.contains(held.BaseId) || !held.IsWorn())
            continue;
        auto id = held.BaseId;
        if (!acTarget.GetEntryById(id))
        {
            auto removal = held;
            removal.Count = -1;
            plan.Remove.push_back(removal);
        }
    }
    for (const auto& desired : acTarget.Entries)
    {
        auto id = desired.BaseId;
        if (skip.contains(id))
            continue;
        const auto held = acCurrent.GetEntryById(id);
        if (!held)
            plan.Add.push_back(desired);
        else if (!held->CanBeMerged(desired))
            plan.Equip.push_back(desired);
    }
    return plan;
}

// Dressing a placed NPC is separate from accepting its bag. Never add, take
// or choose among copies of an item to repair a visual equipment mismatch.
inline bool CanWearHeldPiece(const Inventory& acHeld, const Inventory::Entry& acWorn) noexcept
{
    if (acHeld.LocalOnly || acHeld.Entries.size() > kInventoryLimit || !acWorn.IsWorn() || acWorn.Count != 1 || !ShareableItem(acWorn))
        return false;
    bool found = false;
    for (const auto& entry : acHeld.Entries)
    {
        if (entry.BaseId != acWorn.BaseId)
            continue;
        if (found || entry.IsWorn() || entry.Count != 1 || !ShareableItem(entry))
            return false;
        found = true;
    }
    return found;
}

inline Inventory ForInventoryPeer(const Inventory& acSource, bool aPlayer, bool aActor = true) noexcept
{
    if (aPlayer)
        return DisplayEquipment(acSource);
    return ShareableInventory(acSource, aActor) ? acSource : WithheldInventory();
}

// Precompute a complete change set before any engine call. A null plan means no writes.
// Split equipment changes into a remove and an add. Unchanged stacks are left alone.
inline std::optional<Vector<Inventory::Entry>> InventoryPlan(const Inventory& acCurrent, const Inventory& acTarget, bool aActor) noexcept
{
    if (acCurrent.Partial || acTarget.Partial || !ShareableInventory(acCurrent, aActor) || !ShareableInventory(acTarget, aActor))
        return std::nullopt;

    Vector<Inventory::Entry> result;
    for (const auto& current : acCurrent.Entries)
    {
        const auto next = std::find_if(acTarget.Entries.begin(), acTarget.Entries.end(), [&current](const auto& acItem) { return acItem.CanBeMerged(current); });
        const int32_t keep = next == acTarget.Entries.end() ? 0 : next->Count;
        if (keep < current.Count)
        {
            auto diff = current;
            diff.Count = keep - current.Count;
            result.push_back(diff);
        }
    }
    for (const auto& next : acTarget.Entries)
    {
        const auto current = std::find_if(acCurrent.Entries.begin(), acCurrent.Entries.end(), [&next](const auto& acItem) { return acItem.CanBeMerged(next); });
        const int32_t have = current == acCurrent.Entries.end() ? 0 : current->Count;
        if (have < next.Count)
        {
            auto diff = next;
            diff.Count = next.Count - have;
            result.push_back(diff);
        }
    }
    return result;
}
}
