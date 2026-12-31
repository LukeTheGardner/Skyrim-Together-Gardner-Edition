#pragma once

#include <Gardner/Travel.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <utility>

// Many quests put an invisible box behind the entrance of a place. Whoever walks through it starts their own lesson, scene or fight.
// Somebody who travels to a friend further inside would never touch it, and their quest would wait for something that nobody can see.
namespace Gardner
{
struct Gate
{
    struct Point { float X, Y, Z; };
    uint32_t Quest;
    uint16_t Stage; // the step that the box takes
    uint32_t Room;
    uint16_t First, Count;     // position and number of the checks that hold as long as the box waits for this player
    uint16_t Behind, Behinds; // position and number of the rooms behind it
    bool HasDoor;    // It is so close to a door that a journey can end there.
    Point Door;      // where somebody stands who comes in
    bool Far;        // The corners enclose the part of the room behind the box instead of the one in front of it.
    Point Low, High;

    // Whether somebody stands where such a journey ends, or a few steps from there
    [[nodiscard]] constexpr bool IsAtDoor(uint32_t aCell, const Point& acAt) const noexcept
    {
        const float x = acAt.X - Door.X, y = acAt.Y - Door.Y, z = acAt.Z - Door.Z;
        return HasDoor && aCell == Room && x * x + y * y + z * z < 1024.f * 1024.f;
    }

    // Whether this spot is behind the box, on the way from the entrance
    [[nodiscard]] constexpr bool Leads(std::span<const uint32_t> acRooms, uint32_t aCell, const Point& acAt) const noexcept
    {
        constexpr float cEdge = 64.f;
        if (aCell != Room)
            return IsBehind(acRooms, aCell);
        const bool within = acAt.X >= Low.X - cEdge && acAt.X <= High.X + cEdge && acAt.Y >= Low.Y - cEdge && acAt.Y <= High.Y + cEdge && acAt.Z >= Low.Z - cEdge && acAt.Z <= High.Z + cEdge;
        return within == Far;
    }

    [[nodiscard]] constexpr bool IsBehind(std::span<const uint32_t> acRooms, uint32_t aCell) const noexcept
    {
        const auto rooms = acRooms.subspan(Behind, Behinds);
        return std::find(rooms.begin(), rooms.end(), aCell) != rooms.end();
    }

    template <class Read> [[nodiscard]] constexpr bool Waits(std::span<const Story::Check> acChecks, Read&& aRead) const noexcept
    {
        return Story::Holds(acChecks.subspan(First, Count), aRead);
    }
};

// Somebody whom a quest keeps behind a door that only another quest opens
struct ShutIn
{
    uint32_t Door, Room;
    uint16_t First, Count;
    const char* Text; // what the player reads once the door is open
};

// The box that a journey to this spot leaves out, or nothing. One in the friend's own room comes before one in a room on the way there.
// acAsks can turn a row down.
template <class Read, class Asks>
[[nodiscard]] constexpr const Gate* GateBefore(std::span<const Gate> acGates, std::span<const Story::Check> acChecks, std::span<const uint32_t> acRooms,
                                               uint32_t aCell, const Gate::Point& acAt, Read&& aRead, Asks&& acAsks) noexcept
{
    const Gate* pFound = nullptr;
    for (const Gate& gate : acGates)
        if ((!pFound || (pFound->Room != aCell && gate.Room == aCell)) && gate.Leads(acRooms, aCell, acAt) && acAsks(gate) && gate.Waits(acChecks, aRead))
            pFound = &gate;
    return pFound;
}

// The last boxes that something was done or said about. That does not come again for a while.
struct RecentGates
{
    using Time = std::chrono::steady_clock::time_point;
    static constexpr std::chrono::minutes kAgain{10};

    std::array<std::pair<const Gate*, Time>, 6> Last{};
    size_t Next{};

    void Note(const Gate& acGate, Time aNow) noexcept
    {
        Last[Next] = {&acGate, aNow};
        Next = (Next + 1) % Last.size();
    }

    [[nodiscard]] bool Has(const Gate& acGate, Time aNow) const noexcept
    {
        return std::any_of(Last.begin(), Last.end(), [&](const auto& acEntry) { return acEntry.first == &acGate && aNow < acEntry.second + kAgain; });
    }
};

// What this player's journeys have to do with such boxes. Nobody is sent to the same door over and over, and from there it goes on to
// the friend for free.
struct Entries
{
    RecentGates Doors{}, Hints{};
    std::string Friend{}; // Whoever comes back after a lost connection has another number, but the same name.
    const Gate* pBox{};

    void Arrive(const Gate& acGate, std::string_view aFriend, RecentGates::Time aNow) noexcept
    {
        Doors.Note(acGate, aNow);
        Friend = aFriend;
        pBox = &acGate;
    }

    // Whether the way to this friend is the rest of one that was paid for
    [[nodiscard]] bool GoesOn(std::string_view aFriend, uint32_t aCell) const noexcept { return pBox && !aFriend.empty() && aFriend == Friend && aCell == pBox->Room; }

    // Whoever walks out of that room has gone somewhere else.
    void Walk(uint32_t aCell) noexcept
    {
        if (pBox && aCell != pBox->Room)
            End();
    }

    // The friend is reached, or the player has gone somewhere else.
    void End() noexcept
    {
        Friend.clear();
        pBox = nullptr;
    }
};
}
