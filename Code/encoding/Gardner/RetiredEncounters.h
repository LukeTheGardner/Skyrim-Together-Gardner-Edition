#pragma once

#include <Gardner/BodyTakes.h>
#include <Gardner/GeneratedKills.h>
#include <Gardner/Need.h>
#include <Gardner/InventoryPolicy.h>
#include <Structs/GameId.h>
#include <algorithm>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Gardner
{
// Whether somebody whom one member of a party killed lies dead for whoever comes by later. The list knows everybody the game
// itself has placed. What else a mod does with somebody is unknown here, so only its rolled dungeon enemies count.
inline bool CommonKill(uint32_t aReference, bool aInside, bool aRolled) noexcept
{
    // The game always loads its own five files first.
    if (aReference < 0x05000000)
        return std::binary_search(std::begin(CommonKills), std::end(CommonKills), aReference);
    return aInside && aRolled;
}

// Only ordinary, non-scripted wolf, bear and sabre cat encounter bases
// verified in the local Skyrim master have remains that are known here.
inline bool WildEncounter(GameId aPick) noexcept
{
    if (aPick.ModId)
        return false;
    switch (aPick.BaseId)
    {
    case 0x23ABE: case 0x23ABF:
    case 0x23AB5: case 0x23AB6:
    case 0x23A8A: case 0x23A8B: case 0x23A8C:
        return true;
    default:
        return false;
    }
}

// When a previously live local animal catches up to this session's
// confirmed death, only its species' remaining vanilla drops qualify.
// An empty retained inventory stays empty. Never backfill an old local body.
inline Inventory WildRemains(GameId aPick, const Inventory& acSource) noexcept
{
    Inventory result;
    if (!WildEncounter(aPick) || !ShareableInventory(acSource) || acSource.Partial)
        return result;
    for (const auto& item : acSource.Entries)
    {
        if (item.BaseId.ModId || item.IsWorn() || item.Count < 1 || item.Count > 2)
            continue;
        const auto id = item.BaseId.BaseId;
        const auto pick = aPick.BaseId;
        const bool wolf = (pick == 0x23ABE && id == 0x3AD74) || (pick == 0x23ABF && id == 0x3AD75);
        const bool cat = (pick == 0x23AB5 || pick == 0x23AB6) &&
            (id == (pick == 0x23AB5 ? 0x3AD6Du : 0x3AD6Eu) || id == 0x6BC07 || id == 0x6BC04);
        const bool bear = pick >= 0x23A8A && pick <= 0x23A8C &&
            (id == 0x3AD52u + (pick - 0x23A8Au) || id == 0x6BC02);
        if (wolf || cat || bear)
            result.Entries.push_back(item);
    }
    return result;
}

// Session memory only. No actor handles, server entities, rewards or player data.
class RetiredEncounters
{
public:
    // The game fills a place again once nobody has been there for ten days.
    static constexpr double kHoursToRespawn = 240.;

    struct Defeat
    {
        GameId Kind{};
        double At{};
        Inventory Loot{};
        BodyTakes Takes{};
    };

    // The hours are those that have passed in the world of the party.
    void Record(GameId aRef, GameId aKind, const Inventory& acLoot, double aHours, const BodyTakes& acTakes = {}) noexcept
    {
        if (m_kills.size() >= 1024)
            std::erase_if(m_kills, [aHours](const auto& acKill) { return aHours - acKill.second.At >= kHoursToRespawn; });
        if (!StaticItem(aRef) || aRef == GameId(0, 0x14) || (m_kills.size() >= 1024 && !m_kills.contains(aRef)))
            return;
        m_kills[aRef] = {aKind, aHours, StaticItem(aKind) && acLoot.Entries.size() <= 64 ? ForInventoryPeer(acLoot, false) : WithheldInventory(), acTakes};
    }

    // Every game rolls for itself who stands in a spot, but whoever comes later finds them all fallen. What they carried is
    // only passed on to the same animal or person.
    std::optional<Inventory> Take(GameId aRef, GameId aKind, bool aEligible, double aHours, BodyTakes* apTakes = nullptr) noexcept
    {
        auto it = m_kills.find(aRef);
        if (it == m_kills.end())
            return std::nullopt;
        if (aHours - it->second.At >= kHoursToRespawn)
        {
            m_kills.erase(it);
            return std::nullopt;
        }
        // One player's own game still needs them. That changes nothing for the next one.
        if (!aEligible)
            return std::nullopt;
        auto loot = it->second.Kind == aKind ? std::move(it->second.Loot) : WithheldInventory();
        if (apTakes && !loot.LocalOnly)
            *apTakes = std::move(it->second.Takes);
        m_kills.erase(it);
        return loot;
    }

    // Whether the party has killed whoever stood there. Asking changes nothing.
    [[nodiscard]] bool Knows(GameId aRef, double aHours) const noexcept
    {
        const auto it = m_kills.find(aRef);
        return it != m_kills.end() && aHours - it->second.At < kHoursToRespawn;
    }

    void Forget(GameId aRef) noexcept { m_kills.erase(aRef); }
private:
    std::unordered_map<GameId, Defeat> m_kills;
};

// Everybody whom a party has killed a short while ago, also dragons, people and bosses, and whose blow it was. Whoever comes late to the
// same quest finds them dead as well, even if the body has been left meanwhile. After that everybody has their own fight again, and so has
// whoever has joined the party only since. Members are known by name, as they get a new number with every connection.
class LateFalls
{
public:
    void Record(GameId aRef, uint32_t aStriker, uint64_t aTick, std::vector<std::string> aMembers) noexcept
    {
        // Somebody new has met them alive, and theirs fell without a blow. The others still have the one from before.
        if (const auto it = m_falls.find(aRef); !aStriker && it != m_falls.end() && aTick - it->second.At < kLateFall)
            aStriker = it->second.Striker;
        if (m_falls.size() >= 1024)
            std::erase_if(m_falls, [aTick](const auto& acFall) { return aTick - acFall.second.At >= kLateFall; });
        if (StaticItem(aRef) && aRef != GameId(0, 0x14) && (m_falls.size() < 1024 || m_falls.contains(aRef)))
            m_falls[aRef] = {aStriker, aTick, std::move(aMembers)};
    }

    // Whose blow it was, or zero if nobody can say. Nothing if they have not fallen, or too long ago, or before this player came.
    // Whoever has taken the order only after that (aHeldFor, see StoryService::HeldFor) still has it before them.
    [[nodiscard]] std::optional<uint32_t> Find(GameId aRef, uint64_t aTick, std::string_view aMember, uint64_t aHeldFor = 0) const noexcept
    {
        constexpr uint64_t cOnTheWay = 2000; // The news of both takes a moment.
        const auto it = m_falls.find(aRef);
        return it != m_falls.end() && aTick - it->second.At < kLateFall && (!aHeldFor || aTick - it->second.At <= aHeldFor + cOnTheWay) && std::find(it->second.Members.begin(), it->second.Members.end(), aMember) != it->second.Members.end()
            ? std::optional(it->second.Striker) : std::nullopt;
    }

    // A body that a player has had to themselves asks again and again. Only the first time is news, however long ago that was, and only
    // if the party has not just lost them anyway.
    [[nodiscard]] bool IsNews(GameId aRef, uint64_t aTick, uint32_t aPlayer) noexcept
    {
        if (m_own.size() >= 1024)
            m_own.clear();
        auto& told = m_own[aRef];
        if (std::find(told.begin(), told.end(), aPlayer) != told.end())
            return false;
        told.push_back(aPlayer);
        const auto it = m_falls.find(aRef);
        return it == m_falls.end() || aTick - it->second.At >= kLateFall;
    }

    void Forget(GameId aRef) noexcept
    {
        m_falls.erase(aRef);
        m_own.erase(aRef);
    }
private:
    struct Fall { uint32_t Striker{}; uint64_t At{}; std::vector<std::string> Members; };
    std::unordered_map<GameId, Fall> m_falls;
    std::unordered_map<GameId, std::vector<uint32_t>> m_own; // who has told of a body of their own
};
}
