#pragma once

#include <Gardner/InventoryPolicy.h>
#include <algorithm>
#include <unordered_map>
#include <utility>

namespace Gardner
{
// What has gone out of a body and into it since the party knows it, in that order. The same body lies in every save, and only that
// save knows what its player has put in on an earlier evening. So whoever comes back is told what the others have taken, and nothing
// else leaves the body there.
class BodyTakes
{
public:
    static constexpr size_t kMost = 128;

    void Note(const Inventory::Entry& acChange, const uint32_t aBefore, const String& acWho) noexcept
    {
        if (m_moves.size() >= kMost)
            m_moves.erase(m_moves.begin());
        m_moves.push_back({acChange.BaseId, static_cast<int32_t>(aBefore), acChange.Count, acWho});
    }

    // This player has put such a thing into the body of their own save, and no other game holds it. A single sword of theirs looks
    // just like the one that somebody has taken, so from now on nothing that others take counts for these there.
    void Keep(const GameId& acItem, const String& acWho) noexcept
    {
        if (StaticItem(acItem) && m_kept.size() < kMost && !IsKept(acItem, acWho))
            m_kept.emplace_back(acItem, acWho);
    }

    // The shared one has another list now. What somebody has put into their own one is still there.
    void Restart() noexcept { m_moves.clear(); }

    // What this player's body still holds although others have taken it. A stack counts only if it is as large as the common one was at
    // some time, because anything else is a loot of its own. As long as the shared one holds some of it, both find just that. If it holds
    // none, whatever this player had taken stays, because it is only in there again if they have loaded a save, and then their bag has
    // lost it. A stack of their own is named without a number, because their game may have started anew and know nothing of it.
    [[nodiscard]] Inventory Missed(const Inventory& acHeld, const Inventory& acShared, const String& acWho) const noexcept
    {
        Inventory missed;
        if (acHeld.LocalOnly || m_kept.size() >= kMost)
            return missed;
        for (const auto& item : acHeld.Entries)
        {
            if (!ShareableItem(item))
                continue;
            if (IsKept(item.BaseId, acWho))
            {
                missed.Entries.emplace_back().BaseId = item.BaseId;
                continue;
            }
            int32_t left = item.Count;
            bool met = false, last = true;
            // The same number can come up twice, so the latest time counts.
            for (auto it = m_moves.rbegin(); it != m_moves.rend() && !met; ++it)
            {
                if (it->Item != item.BaseId)
                    continue;
                if (std::exchange(last, false) && it->Before + it->Count == item.Count)
                    break;
                left += it->Who == acWho ? 0 : it->Count;
                met = it->Before == item.Count;
            }
            auto id = item.BaseId;
            const int32_t shared = acShared.GetEntryCountById(id);
            left = shared > 0 ? shared : std::max(left, 0);
            if (!met || left >= item.Count)
                continue;
            auto& entry = missed.Entries.emplace_back();
            entry.BaseId = id;
            entry.Count = item.Count - left;
        }
        return missed;
    }

private:
    [[nodiscard]] bool IsKept(const GameId& acItem, const String& acWho) const noexcept
    {
        return std::any_of(m_kept.begin(), m_kept.end(), [&](const auto& acKept) { return acKept.first == acItem && acKept.second == acWho; });
    }

    struct Move
    {
        GameId Item{};
        int32_t Before{};
        int32_t Count{};
        String Who{};
    };
    Vector<Move> m_moves;
    Vector<std::pair<GameId, String>> m_kept;
};

// The same for this player's own game, which also knows what no server could hear of. It counts by the game's own numbers, because the
// others exist only with a connection, and for as long as the game runs. In a save from before, or when the game has put somebody new in
// the same place, the thing is not in there, and nothing here notices that. At worst an equal one that somebody has taken then stays,
// which is better than losing one of this player's own.
class OwnDeposits
{
public:
    void Move(const uint32_t aBody, const uint32_t aItem, const int32_t aCount) noexcept
    {
        if (!aItem)
            return;
        if (aCount > 0)
            m_bodies[aBody][aItem] += aCount;
        else if (Has(aBody, aItem) && (m_bodies[aBody][aItem] += aCount) <= 0)
            m_bodies[aBody].erase(aItem);
    }
    // Whether this player has put in some of these and not taken them out again
    [[nodiscard]] bool Has(const uint32_t aBody, const uint32_t aItem) const noexcept
    {
        const auto it = m_bodies.find(aBody);
        return it != m_bodies.end() && it->second.contains(aItem);
    }

private:
    std::unordered_map<uint32_t, std::unordered_map<uint32_t, int64_t>> m_bodies;
};

inline OwnDeposits g_ownDeposits;
}
