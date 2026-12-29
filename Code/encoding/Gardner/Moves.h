#pragma once

#include <Gardner/Realm.h>
#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <string_view>
#include <vector>

namespace Gardner
{
// What an actor tries to do and the state it does that in. The values of its animation graph differ all the time and don't count.
constexpr uint64_t MoveOf(std::initializer_list<uint32_t> aParts, std::string_view aEvent) noexcept
{
    uint64_t move = 0xCBF29CE484222325;
    const auto add = [&move](uint32_t aPart) { move = (move ^ aPart) * 0x100000001B3; };
    for (const uint32_t part : aParts)
        add(part);
    for (const char letter : aEvent)
        add(static_cast<uint8_t>(letter));
    return move;
}

// The engine asks a body in every frame for something it can't do, for example to put a weapon away while it still lies in its
// alcove. The first time tells the others everything. For each further one their copy would have to do the same again, and
// what really happens has to wait behind that.
struct Attempts
{
    struct Try
    {
        uint64_t Move{}, At{};
        constexpr bool Again(uint64_t aMove, uint64_t aNow, uint64_t aWithin) const noexcept
        {
            return At && Move == aMove && aNow >= At && aNow - At <= aWithin;
        }
    };

    Try Refused[4]{};
    Try Done{};
    uint32_t Next{}, Repeats{};
    uint32_t Tried{}; // The last action, whether or not the others heard of it

    // Whether the others have to hear of it. Several refused moves can take turns. One that the engine carries out again and
    // again without any change in the actor's state comes in every frame, and two real ones are never that close.
    constexpr bool IsNews(uint64_t aMove, bool aDone, uint64_t aNow) noexcept
    {
        if (aDone)
        {
            const bool again = Done.Again(aMove, aNow, 100);
            Done = {aMove, aNow};
            Repeats += again;
            return !again;
        }
        for (auto& known : Refused)
        {
            if (!known.Again(aMove, aNow, 1000))
                continue;
            known.At = aNow;
            ++Repeats;
            return false;
        }
        Refused[Next++ % 4] = {aMove, aNow};
        return true;
    }
};

// More moves than this never wait for a copy that keeps up.
constexpr size_t kMostWaiting = 32;
// Playback is a fraction of a second behind the owner. A move that is this late belongs to a moment that is over.
constexpr uint64_t kLateMove = 1000;

// Somebody stops what they do with the same action that they have begun it with.
constexpr uint32_t kIdle = 0x13002;
inline bool EndsIdle(std::string_view aEvent) noexcept
{
    const auto same = [](char aLetter, char aLower) { return (aLetter | 0x20) == aLower; };
    for (const std::string_view word : {"stop", "exit", "default"})
        if (std::search(aEvent.begin(), aEvent.end(), word.begin(), word.end(), same) != aEvent.end())
            return true;
    return false;
}

// Moves wait while a body isn't ready for them or while the game stands still. One by one, the copy would go through all of
// it long after the owner's one. The newest of each kind, in the same order, leave it as they have left the owner's: down or
// on its feet, in its seat or out of it, with or without a weapon in its hand. A late blow would hit somebody who has long
// moved on. Nor does the end of somebody's work get lost behind what they have done after it, or they would go on with it here.
// The first ones, which rebuild a pose, stay as they are. Returns how many are gone.
template <class TMoves> size_t Shorten(TMoves& aMoves, size_t aFirst, uint64_t aLateBefore) noexcept
{
    const size_t before = aMoves.size();
    if (before <= aFirst)
        return 0;
    std::vector<uint64_t> newer;
    bool ended = false;
    auto it = aMoves.end();
    for (size_t left = before - aFirst; left; --left)
    {
        --it;
        const bool blow = Swing(it->ActionId, it->EventName);
        const bool idle = it->ActionId == kIdle, ends = idle && EndsIdle(it->EventName);
        const uint64_t kind = uint64_t{it->ActionId} << 2 | (ends ? 2u : 0u) | (blow ? 1u : 0u);
        if ((blow && it->Tick < aLateBefore) || (idle && ended) || std::find(newer.begin(), newer.end(), kind) != newer.end())
            it = aMoves.erase(it);
        else
        {
            newer.push_back(kind);
            ended |= ends;
        }
    }
    return before - aMoves.size();
}
}
