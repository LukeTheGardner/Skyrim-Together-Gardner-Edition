#pragma once

#include <Gardner/GeneratedCopies.h>
#include <algorithm>
#include <iterator>

namespace Gardner
{
// How somebody from a partner's game appears here. The scripts of their record run on the copy as well, and to those
// scripts the player is whoever sits at this computer.
struct CopyPlan
{
    bool Here{true};
    uint32_t Instead{}; // a harmless record that looks the same
    bool Fades{};       // goes away alive when they die in the partner's game
    bool operator==(const CopyPlan&) const = default;
};

inline bool MeddlingAlive(uint32_t aRecord) noexcept
{
    return std::binary_search(std::begin(MeddlesAlive), std::end(MeddlesAlive), aRecord);
}

// Nobody has read the scripts of other plugins. Their people stay visible, but they don't die here.
inline bool MeddlingInDeath(uint32_t aRecord) noexcept
{
    return aRecord >= 0x5000000 || std::binary_search(std::begin(MeddlesInDeath), std::end(MeddlesInDeath), aRecord);
}

inline uint32_t LookalikeOf(uint32_t aRecord) noexcept
{
    const auto it = std::lower_bound(std::begin(Lookalikes), std::end(Lookalikes), aRecord,
                                     [](const Lookalike& acEntry, uint32_t aId) { return acEntry.Record < aId; });
    return it != std::end(Lookalikes) && it->Record == aRecord ? it->Shown : 0;
}

// These ask a marker of their place or the level of this player whether they may be here at all, and switch themselves off. On a copy
// the answer is always no: a cultist at the pillars of Solstheim, a hunter in a cocoon and the wounded in the war camps.
inline bool SwitchesItselfOff(uint32_t aRecord) noexcept
{
    return aRecord == 0x403BD91 || aRecord == 0x2002B58 || aRecord == 0xFD826 || aRecord == 0xFD8AA;
}

// People whom a quest makes to walk, stand or fight at a player's side. Each save has its own ones, and no other quest makes anybody from
// these records. Some are put there by a script, which gives them their part a moment later. That is how the fallen are replaced.
struct Companion
{
    uint32_t Record;
    bool Scripted;
};
inline constexpr Companion Squads[] = {
    {0x1BC96, true}, {0x1BC9C, true},   // whoever replaces a fallen soldier in Korvanjund
    {0x46EFC, true}, {0x46EFD, true},   // the guards at the trap for Odahviing
    {0x54A7A, true}, {0x54A7D, true},   // the crowd after the last battle of the civil war
    {0x6CD5A, false},                   // Salma in Ironbind Barrow. Beem-Ja is none, the party fights him together
    {0xA27CC, true}, {0xA4A3B, true},   // the guards at the western watchtower
    {0xABEDE, true}, {0xABEE1, true},   // Korvanjund
    {0xB799D, false},                   // the survivor of the watchtower
    {0xC4409, false}, {0xC440A, false}, // Geirlund and Vidrald at Northwatch Keep
    {0x101996, true}, {0x101997, true}, // the watchtower
    {0x10D4B2, true}, {0x10D4B3, true}, {0x10D4B4, true}, {0x10D4B5, true}, // the prisoners whom the civil war frees from a fort
    {0x10D4B6, true}, {0x10D4B7, true}, {0x10D4B8, true}, {0x10D4B9, true},
    {0x2019820, false},                 // the troll on the way to Castle Volkihar
    {0x401F189, false},                 // Bilgemuck
};

inline const Companion* FindSquad(uint32_t aRecord) noexcept
{
    const auto it = std::lower_bound(std::begin(Squads), std::end(Squads), aRecord,
                                     [](const Companion& acEntry, uint32_t aId) { return acEntry.Record < aId; });
    return it != std::end(Squads) && it->Record == aRecord ? it : nullptr;
}

// Whether somebody made by a partner's quest can have the name and the temper of the quest's record here and the body that a list has
// given them. If that record has a script that would change this save, the body alone has to do.
inline bool LendsBody(uint32_t aMadeFrom, uint32_t aPick) noexcept
{
    return aMadeFrom && aPick && aMadeFrom < 0xFF000000 && aMadeFrom != aPick && !SwitchesItselfOff(aMadeFrom) &&
           !MeddlingAlive(aMadeFrom) && !MeddlingInDeath(aMadeFrom);
}

// A stand-in gets a record of its own, made from the placed one and from what a leveled list has put in its place. It has
// the scripts of both. Any other copy is made from just one of them.
inline CopyPlan PlanCopy(uint32_t aBase, uint32_t aPick, bool aStandIn) noexcept
{
    const uint32_t main = aPick ? aPick : aBase;
    const uint32_t placed = aStandIn && aPick ? aBase : 0;
    if (!MeddlingAlive(main))
    {
        if (placed && MeddlingAlive(placed))
            return {true, main, MeddlingInDeath(main)};
        return {true, 0, MeddlingInDeath(main) || (placed && MeddlingInDeath(placed))};
    }
    uint32_t shown = LookalikeOf(main);
    if (!shown && placed)
        shown = LookalikeOf(placed);
    return {shown != 0, shown, true};
}
}
