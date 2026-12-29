#pragma once

#include <Gardner/GeneratedMovers.h>
#include <Gardner/PlainItems.h>
#include <algorithm>
#include <iterator>

namespace Gardner
{
constexpr uint8_t OpenWay = 1, ClosedDoor = 3; // as the game counts them

// An object somebody uses, the way one of the games sees it at that moment
struct Touched
{
    uint32_t Reference{};
    bool Door{};         // one that stays in this place, not the way into another
    bool Held{};         // by a role in a quest, or by a script that does not let it move
    bool Locked{};
    uint8_t OpenState{}; // of the door itself, or of what a lever moves. A raised bridge and running blades are closed.
};

inline const Mover* FindMover(uint32_t aReference) noexcept
{
    const auto it = std::lower_bound(std::begin(Movers), std::end(Movers), aReference,
                                     [](const Mover& r, uint32_t id) { return r.Lever < id; });
    return it != std::end(Movers) && it->Lever == aReference ? it : nullptr;
}

// What moves when somebody uses this. Two chains can pull up the same gate, and a door can have a lever and a handle.
inline uint32_t MovedBy(uint32_t aReference) noexcept
{
    const auto* pMover = FindMover(aReference);
    return pMover && pMover->Part ? pMover->Part : aReference;
}

// Plain doors and a few levers move in both games of a party. Everything else a player uses gives something, takes something
// or tells a story, and in the other game it would do that to somebody who never touched it. Each game asks this about its own copy.
inline bool MovesTogether(const Touched& acObject) noexcept
{
    if (acObject.Held || acObject.Locked)
        return false;
    if (!acObject.Door)
    {
        // Few doors with a lever can be opened by hand, and no gate, so nobody closes one behind a partner who is already through.
        // Whoever finds it on the other side than the partner is back in step after the next pull. Nobody raises a bridge under
        // them or starts blades again either.
        const auto* pMover = FindMover(acObject.Reference);
        return pMover && (!pMover->Part || acObject.OpenState == ClosedDoor);
    }
    // The game always loads its own five files first. What else a mod's door does is unknown here.
    return acObject.Reference < 0x05000000 && !std::binary_search(std::begin(PersonalDoors), std::end(PersonalDoors), acObject.Reference);
}

// A lock that one player has picked is open for the whole party, on a plain door as well as on a chest. One that has a key,
// or that no pick can open, stays as it is for everybody else.
inline bool OpensTogether(Touched aObject, bool aChest, uint8_t aLevel, bool aHasKey) noexcept
{
    if (aLevel == 255 || aHasKey)
        return false;
    aObject.Locked = false;
    return aChest ? !aObject.Held && aObject.Reference < 0x05000000 : aObject.Door && MovesTogether(aObject);
}

// What an NPC picks up also goes into the partner's copy of them, and the loot of a body is common. So a thing that lies in the
// world only once stays out of it. The player who searches the body second would lose it for good. What an NPC has dropped
// before left the copy as well, and has to come back.
inline bool CarriedTogether(uint32_t aReference, uint32_t aBase) noexcept
{
    return aReference >= 0xFF000000 || PlainBase(aBase);
}
}
