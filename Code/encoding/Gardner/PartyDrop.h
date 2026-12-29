#pragma once

#include <Gardner/GeneratedGiftIds.h>
#include <Gardner/PlainItems.h>
#include <Structs/GroundDrop.h>

namespace Gardner
{
// More than what the party finds in chests and on enemies. A guard's armor or a cabbage soup can go to a friend as well.
inline bool Transferable(const GameId& acBase) noexcept
{
    return !acBase.ModId && (PlainBase(acBase.BaseId) || GiftBase(acBase.BaseId));
}

// Why something on the ground is not offered to the party
enum class OnlyYours : uint8_t
{
    No,
    Kind,
    Expansion,
    Unlisted,
    Stack,
    Quest,
    Enchanted,
    Used,
    Poisoned,
    Named,
    Improved,
    Stolen,
};

inline const char* Why(OnlyYours aReason) noexcept
{
    switch (aReason)
    {
    case OnlyYours::Kind: return "Only you can see this one: friends can get weapons, armor, arrows, potions and food.";
    case OnlyYours::Expansion: return "Only you can see this one: it comes from an expansion or a mod.";
    case OnlyYours::Unlisted: return "Only you can see this one: it may be rare or belong to a quest.";
    case OnlyYours::Stack: return "Only you can see this one: it is a whole stack. Drop them one at a time for a friend.";
    case OnlyYours::Quest: return "Only you can see this one: a quest of yours needs it.";
    case OnlyYours::Enchanted: return "Only you can see this one: somebody has enchanted it.";
    case OnlyYours::Used: return "Only you can see this one: its magic is partly used up.";
    case OnlyYours::Poisoned: return "Only you can see this one: there is poison on it.";
    case OnlyYours::Named: return "Only you can see this one: it has a name of its own.";
    case OnlyYours::Improved: return "Only you can see this one: somebody has improved it.";
    case OnlyYours::Stolen: return "Only you can see this one: it is stolen.";
    default: return "";
    }
}

inline bool SameDrop(const GroundDrop& acA, const GroundDrop& acB) noexcept
{
    return acA.Token && acA.Token == acB.Token && acA.Owner == acB.Owner && acA.Base == acB.Base && acA.Cell == acB.Cell;
}

inline bool WithinReach(const glm::vec3& acPoint, const glm::vec3& acOrigin, float aRange) noexcept
{
    const auto delta = acPoint - acOrigin;
    return glm::dot(delta, delta) <= aRange * aRange && glm::all(glm::lessThan(glm::abs(acPoint), glm::vec3(1048575.f)));
}
}
