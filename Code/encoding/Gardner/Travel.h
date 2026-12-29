#pragma once

#include <Gardner/SessionBoundary.h>
#include <Gardner/Motion.h>
#include <Gardner/Story.h>
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <limits>
#include <span>
#include <utility>

namespace Gardner
{
// A place on the way to a friend. The space is the land outdoors and the room indoors.
struct Spot
{
    uint32_t Space{};
    float X{}, Y{}, Z{};

    // The square of the distance. Nothing leads from one space to another.
    [[nodiscard]] float Away(const Spot& acOther) const noexcept
    {
        const float x = X - acOther.X, y = Y - acOther.Y, z = Z - acOther.Z;
        return Space && Space == acOther.Space ? x * x + y * y + z * z : std::numeric_limits<float>::infinity();
    }
};

// Going through a loading screen may take longer than the reply. No replay or
// retry on timeout. A new click is required after the player is ready again.
struct Travel
{
    using Clock = std::chrono::steady_clock;
    using Time = Clock::time_point;
    // What a journey to a friend costs, in gold. The party menu says so on its button, see TRAVEL_FARE there.
    static constexpr int32_t kFare = 200;
    uint64_t Sequence{};
    uint64_t Pending{};
    uint32_t Origin{};
    SessionBoundary::Stamp Session{};
    Time Expires{}, Earliest{};
    uint32_t Destination{};
    Time ReadySince{}, Asked{};
    Spot From{}, To{};
    int32_t Fare{}; // It is due once the traveller stands there, and only once.

    uint64_t Begin(Time aNow, uint32_t aCell, SessionBoundary::Stamp aSession) noexcept
    {
        if (!aCell || aNow < Earliest || Destination || (Pending && aNow < Expires))
            return 0;
        Origin = aCell;
        Session = aSession;
        Expires = aNow + std::chrono::seconds(4);
        Pending = ++Sequence;
        return Pending;
    }

    bool Consume(Time aNow, uint64_t aTicket, uint32_t aCell, SessionBoundary::Stamp aSession) noexcept
    {
        if (!aTicket || aTicket != Pending)
            return false;
        Pending = 0;
        Earliest = aNow + std::chrono::seconds(2);
        return aNow < Expires && aCell == Origin && aSession == Session;
    }

    void Moving(Time aNow, uint32_t aCell, const Spot& acFrom, const Spot& acTo, int32_t aFare) noexcept
    {
        Destination = aCell;
        Expires = aNow + std::chrono::seconds(30);
        ReadySince = {};
        Asked = aNow;
        From = acFrom;
        To = acTo;
        Fare = aFare;
    }

    // Whether the traveller is there. The game can put them down right behind the edge of the cell. If it has not moved them at all,
    // they are still nearer to where they left.
    [[nodiscard]] bool Reached(const Spot& acHere) const noexcept
    {
        constexpr float cNear = 2048.f * 2048.f;
        const float left = To.Away(acHere);
        return Destination && left < cNear && left < From.Away(acHere);
    }

    // The gold that is due now. Whoever asks for it takes it, and there is nothing left for a second time.
    [[nodiscard]] int32_t TakeFare() noexcept { return Destination ? 0 : std::exchange(Fare, 0); }

    void Reset() noexcept
    {
        Pending = Destination = 0;
        Earliest = {};
        ReadySince = {};
        Fare = 0;
    }

    enum class Stand { Busy, Elsewhere, There }; // Busy is in a loading screen, in a menu or on the ground.
    enum class Result { Waiting, Cancelled, Arrived, Timeout };
    Result Poll(Time aNow, Stand aStand, SessionBoundary::Stamp aSession) noexcept
    {
        if (!Pending && !Destination)
            return Result::Waiting;
        if (Session != aSession)
        {
            Reset();
            return Result::Cancelled;
        }
        // Nobody asks while the game loads, and that can take longer than the whole time for the way. It does not count.
        const bool loaded = aNow - std::exchange(Asked, aNow) > std::chrono::seconds(1);
        if (Destination && (loaded || aStand == Stand::Busy))
            Expires = std::max(Expires, aNow + std::chrono::seconds(10));
        if (Destination && aStand == Stand::There)
        {
            if (ReadySince == Time{} || loaded)
                ReadySince = aNow;
            if (aNow - ReadySince < std::chrono::seconds(1))
                return Result::Waiting;
            Destination = 0;
            return Result::Arrived;
        }
        ReadySince = {};
        if (aNow < Expires)
            return Result::Waiting;
        Reset();
        Earliest = aNow + std::chrono::seconds(2);
        return Result::Timeout;
    }
};

[[nodiscard]] constexpr bool FreshDestination(uint64_t aNow, uint64_t aSample) noexcept
{
    return aSample && aNow >= aSample && aNow - aSample <= 2000;
}

// A cell or a whole worldspace that belongs to a story, with checks about the player's own quests
struct Place
{
    uint32_t Id;
    uint16_t First; // position and number of the checks
    uint16_t Count;
};

// Whether the player's own story lets them visit a place. A listed place opens with its checks, or never if it has none.
// aWorld is zero indoors.
template <class Read>
[[nodiscard]] constexpr bool Opened(std::span<const Place> acClosed, std::span<const Story::Check> acChecks, uint32_t aCell, uint32_t aWorld,
                                    Read&& aRead) noexcept
{
    for (const Place& place : acClosed)
        if ((place.Id == aCell || place.Id == aWorld) && (!place.Count || !Story::Holds(acChecks.subspan(place.First, place.Count), aRead)))
            return false;
    return true;
}

// Whether the player's own story needs them in the place where they are
template <class Read>
[[nodiscard]] constexpr bool Needed(std::span<const Place> acHeld, std::span<const Story::Check> acChecks, uint32_t aCell, uint32_t aWorld,
                                    Read&& aRead) noexcept
{
    for (const Place& place : acHeld)
        if ((place.Id == aCell || place.Id == aWorld) && Story::Holds(acChecks.subspan(place.First, place.Count), aRead))
            return true;
    return false;
}

// Whether the player has got into a place of somebody else's story. It hasn't opened for them, and no quest that opens it runs.
template <class Read>
[[nodiscard]] constexpr bool Stranded(std::span<const Place> acClosed, std::span<const Story::Check> acChecks, uint32_t aCell, uint32_t aWorld,
                                      Read&& aRead) noexcept
{
    for (const Place& place : acClosed)
        if (place.Id == aCell || place.Id == aWorld)
            for (const Story::Check& check : acChecks.subspan(place.First, place.Count))
                if (aRead(Story::Check{check.About, 0, 1, Story::Fact::Running, Story::Relation::Equal, false}))
                    return false;
    return !Opened(acClosed, acChecks, aCell, aWorld, aRead);
}

enum class Refusal : uint8_t
{
    None,
    Story, // the player's own story needs them where they are
    Scene, // a scene or a script has the player
    Fight,
    Forbidden // the game has switched travel off
};

// What the game says about a player who wants to leave
struct Departure
{
    bool Needed{};
    bool Scene{};
    bool Fight{};
    bool Forbidden{};
    bool Stranded{};
};

// Why a player can't leave. Nobody stays locked in by a story that isn't theirs, so fights and travel bans don't count for
// somebody who is stranded there.
[[nodiscard]] constexpr Refusal Leave(const Departure& acFrom) noexcept
{
    if (acFrom.Needed)
        return Refusal::Story;
    if (acFrom.Scene)
        return Refusal::Scene;
    if (acFrom.Stranded)
        return Refusal::None;
    if (acFrom.Fight)
        return Refusal::Fight;
    return acFrom.Forbidden ? Refusal::Forbidden : Refusal::None;
}
}
