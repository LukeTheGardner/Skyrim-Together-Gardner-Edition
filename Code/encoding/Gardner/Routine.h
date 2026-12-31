#pragma once

#include "MoveQueue.h"

#include <cstdint>
#include <cmath>
#include <string_view>

namespace Gardner
{
// A continuing walk cycle with fresh, stationary samples is different from
// a missing packet. Track displacement from an anchor, not frame-to-frame
// distance, so a slow walk is not mistaken for a stall.
// Somebody who does not move at all belongs to a game that stands still, in a
// menu for instance. That shows sooner, and it ends with the first real step.
struct StationaryStride
{
    uint64_t Since{}, Last{}, Moved{};
    float X{}, Y{}, Z{}, LastX{}, LastY{}, LastZ{};
    bool Held{}, Still{};

    bool Observe(uint64_t aTick, float aX, float aY, float aZ, bool aWalking) noexcept
    {
        if (!aWalking || !aTick || !std::isfinite(aX) || !std::isfinite(aY) || !std::isfinite(aZ))
        {
            *this = {};
            return false;
        }
        const float dx = aX - X, dy = aY - Y, dz = aZ - Z;
        const float away = dx * dx + dy * dy + dz * dz;
        const bool moved = aX != LastX || aY != LastY || aZ != LastZ;
        if (!Last || aTick < Last || aTick - Last > 500 || away > 36.f || (Still && moved))
        {
            Since = Moved = aTick;
            X = aX;
            Y = aY;
            Z = aZ;
        }
        else if (moved)
            Moved = aTick;
        Last = aTick;
        LastX = aX;
        LastY = aY;
        LastZ = aZ;
        Still = aTick - Moved >= 400;
        Held = Still || aTick - Since >= 900;
        return Held;
    }
};

// Legs without speed still go through the walk, in slow motion. The walk has to end, and begin again when the actor goes on.
// Every walking creature of the game knows both events.
struct Halt
{
    bool Halted{};
    bool Started{}; // since somebody has last asked

    [[nodiscard]] const char* Set(bool aStill, bool aWalking) noexcept
    {
        if (aStill == Halted)
            return nullptr;
        Halted = aStill;
        Started = !aStill && aWalking;
        return aStill ? "moveStop" : aWalking ? "moveStart" : nullptr;
    }
};

// A script of this save can put somebody to another place while a partner's game runs them. Nothing moves a copy but that game, so
// nobody would learn of it. This remembers the place, in case the partner's quest doesn't send them there as well. It stays when the copy
// passes from one partner to the next.
struct SentAway
{
    static constexpr float kFar = 512.f; // two who stand closer than this become one again, see MayMeet
    static constexpr double kLasts = 10000.;

    bool Known{};
    bool Alone{}; // the partner's one has had the time to come after, and has not
    bool Doubt{}; // perhaps this save has sent them back since then. Each game needs its own one, but it stays where the partner's one is.
    float X{}, Y{}, Z{};
    uint32_t Space{}; // the interior or the land with that place, or zero if the game has not told

    // Something has already moved the copy itself. Skyrim can also put it into another house and leave it at the old numbers, because
    // HookSetPosition holds only those. That says nothing about where in there.
    void Look(float aX, float aY, float aZ, uint32_t aSpace, double aNow) noexcept
    {
        // At last it shows which house the numbers belong to.
        if (Counts(aNow) && !Space && ShownAt != 0. && ShownSpace && aSpace != ShownSpace && Near(aX, aY, aZ, ShownX, ShownY, ShownZ))
            Space = aSpace;
        if (ShownAt != 0. && aNow <= ShownAt + 1000. && !Near(aX, aY, aZ, ShownX, ShownY, ShownZ) && !JustLeft(aX, aY, aZ, aNow))
            Wish(aX, aY, aZ, aSpace, aNow);
    }

    // What the game has asked for since the last time
    void Hear(const MoveQueue::Order& acOrder, double aNow) noexcept
    {
        if (acOrder.Moved)
            Wish(acOrder.X, acOrder.Y, acOrder.Z, acOrder.Space, aNow);
        // A copy that stands in the house of the order by now says nothing about the one before.
        if (acOrder.Back && (ShownSpace ? acOrder.BackSpace == ShownSpace : acOrder.BackSpace != Space))
            Return(acOrder.Exact, aNow);
    }

    // Sent back to where the partner's one is, or the engine has only said once more where that is. Going to the place before would be
    // wrong in one case, and sharing them in the other one.
    void Return(bool aExact, double aNow) noexcept
    {
        if (!Counts(aNow))
            return;
        if (aExact || aNow <= Since + 250.)
            Doubt = true;
        else
            Known = Alone = Doubt = false;
    }

    // This save wants them there. The engine can still hold on to the place that they have just left, and that is no wish.
    void Wish(float aX, float aY, float aZ, uint32_t aSpace, double aNow) noexcept
    {
        const bool elsewhere = aSpace && ShownSpace && aSpace != ShownSpace;
        if (!elsewhere && ShownAt != 0. && Near(aX, aY, aZ, ShownX, ShownY, ShownZ))
        {
            // Only a move that names its space can send them back, because the engine sets a position for many reasons. The copy itself
            // is in the other house already, see MoveQueue, so this game has to bring its own one home.
            if (aSpace)
                Return(true, aNow);
            return;
        }
        if (!elsewhere && JustLeft(aX, aY, aZ, aNow))
            return;
        // The other house already, but still the old numbers. That belongs to the move before.
        if (elsewhere && Counts(aNow) && aSpace == Space && aNow <= Since + 250. && Near(aX, aY, aZ, ShownX, ShownY, ShownZ))
            return;
        // A script can ask again and again. The time runs from the first one.
        const bool again = Counts(aNow) && Near(aX, aY, aZ, X, Y, Z) && (!aSpace || !Space || aSpace == Space);
        if (!again)
        {
            Since = aNow;
            Alone = Doubt = false;
        }
        // There after all
        if (aSpace)
            Doubt = false;
        if (aSpace || !again)
            Space = aSpace;
        Known = true;
        X = aX;
        Y = aY;
        Z = aZ;
    }

    // Where they stood until now
    void Leave(float aX, float aY, float aZ, double aNow) noexcept
    {
        LeftX = aX;
        LeftY = aY;
        LeftZ = aZ;
        LeftAt = aNow;
    }

    // Where the partner's game has them
    void Show(float aX, float aY, float aZ, uint32_t aSpace, double aNow) noexcept
    {
        const bool moves = ShownAt != 0. && !Near(aX, aY, aZ, ShownX, ShownY, ShownZ);
        // The copy is in the other house without having moved. That was this save, see Look, and the partner's one is still where it was.
        if (Counts(aNow) && ShownAt != 0. && !moves && Space && aSpace == Space && ShownSpace)
            aSpace = ShownSpace;
        if (moves)
            Leave(ShownX, ShownY, ShownZ, aNow);
        ShownX = aX;
        ShownY = aY;
        ShownZ = aZ;
        ShownSpace = aSpace;
        ShownAt = aNow;
        if (!Counts(aNow) || (Near(aX, aY, aZ, X, Y, Z) && (!Space || !aSpace || Space == aSpace)))
            Known = false;
        Alone = Known && aNow >= Since + 2500.;
    }

    // Whether the place still counts for this save's own one
    [[nodiscard]] bool Counts(double aNow) const noexcept { return Known && aNow <= Since + kLasts; }

    float ShownX{}, ShownY{}, ShownZ{}, LeftX{}, LeftY{}, LeftZ{};
    uint32_t ShownSpace{};
    double ShownAt{}, LeftAt{}, Since{};

private:
    [[nodiscard]] bool JustLeft(float aX, float aY, float aZ, double aNow) const noexcept { return LeftAt != 0. && aNow < LeftAt + 2000. && Near(aX, aY, aZ, LeftX, LeftY, LeftZ); }
    [[nodiscard]] static constexpr bool Near(float aX, float aY, float aZ, float aToX, float aToY, float aToZ) noexcept
    {
        const float x = aX - aToX, y = aY - aToY, z = aZ - aToZ;
        return x * x + y * y + z * z < kFar * kFar;
    }
};

// Whether somebody gets on as fast as a slow walk, and is not just put somewhere else (in game units and milliseconds)
[[nodiscard]] constexpr bool CoversGround(float aWay, uint64_t aTime) noexcept
{
    const float speed = aTime && aTime < 1000 ? aWay * 1000.f / static_cast<float>(aTime) : 0.f;
    return speed >= 45.f && speed < 2000.f;
}

// The owner's game tells only once that somebody begins to walk. Whoever appears here when they are already on their way, or whose
// body has not taken that step, would glide along on legs that stand still. So the walk is begun for them, once until they stop.
struct Legs
{
    bool Go{};
    uint64_t Since{}, Rests{};

    [[nodiscard]] static constexpr bool Is(std::string_view aEvent, std::string_view aName) noexcept
    {
        if (aEvent.size() != aName.size())
            return false;
        for (size_t i = 0; i < aName.size(); ++i)
            if ((aEvent[i] | 32) != (aName[i] | 32))
                return false;
        return true;
    }

    // A move that the body has taken
    void Played(std::string_view aEvent) noexcept
    {
        if (Is(aEvent, "moveStart"))
            Go = true, Rests = 0; // The pose that goes with it may follow a little later.
        else if (Is(aEvent, "moveStop"))
            Go = false;
    }

    // True once if the walk has to be begun. The step itself is often on its way still, so that gets a moment.
    [[nodiscard]] bool Observe(uint64_t aNow, bool aWalking) noexcept
    {
        if (!aWalking)
        {
            Since = 0;
            if (!Rests || aNow < Rests)
                Rests = aNow;
            // The stop has not come through either.
            Go &= aNow - Rests < 1000;
            return false;
        }
        Rests = 0;
        if (Go)
        {
            Since = 0;
            return false;
        }
        if (!Since || aNow < Since)
            Since = aNow;
        if (aNow - Since < 300)
            return false;
        Go = true;
        Since = 0;
        return true;
    }
};

// Somebody at a forge or on a chair changes hands. Their pose came over the wire, and the mind of this game knows of no seat.
// It walks to the workplace, and the body turns and twitches there because it never got up. A game that knows of the seat gets
// up first, so steps in that pose tell the two apart. She tries them in every frame, and the others hear only of the first.
struct Rise
{
    uint64_t Since{}, Last{};
    bool Done{true};

    static bool Step(uint32_t aAction) noexcept
    {
        return (aAction >= 0x5EDC9 && aAction <= 0x5EDCE && aAction != 0x5EDCA && aAction != 0x5EDCB) || // Move forward, backward, left, right
               aAction == 0x959F8 || aAction == 0x959FC || aAction == 0x959FD;                          // Start to move, turn right, turn left
    }

    // True once, when the body has to be freed from the pose.
    bool Observe(uint64_t aNow, bool aAtStation, uint32_t aAction) noexcept
    {
        if (Done)
            return false;
        if (!aAtStation)
        {
            Done = true;
            return false;
        }
        if (!Step(aAction))
            return false;
        if (!Since || aNow < Last || aNow - Last > 3000)
            Since = aNow;
        Last = aNow;
        Done = aNow - Since >= 900;
        return Done;
    }
};

// One package check per stall. Require travel and a cooldown before another
// check. A motionless guard may be on duty. Only check an idle actor after
// transfer, or sustained movement in a very small area.
struct Routine
{
    uint64_t Since{}, Last{};
    float X{}, Y{}, Z{};
    bool Adopted{}, Checked{};
    uint64_t CheckedAt{};

    // A temporary veto is not a package evaluation. Preserve the handoff
    // and require a new full observation period before checking again.
    void Defer() noexcept
    {
        Since = Last = CheckedAt = 0;
        Checked = false;
    }

    bool Observe(uint64_t aNow, float aX, float aY, float aZ, bool aMoving, bool aFree) noexcept
    {
        if (Checked)
        {
            const float dx = aX - X, dy = aY - Y, dz = aZ - Z;
            if (!aFree || !aMoving || !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(dz) ||
                aNow < CheckedAt || aNow - CheckedAt < 30000 || dx * dx + dy * dy + dz * dz < 192.f * 192.f)
                return false;
            *this = {};
        }
        if (!aFree || !std::isfinite(aX) || !std::isfinite(aY) || !std::isfinite(aZ))
        {
            Since = Last = 0;
            return false;
        }
        const float dx = aX - X, dy = aY - Y, dz = aZ - Z;
        const float distance = dx * dx + dy * dy + dz * dz;
        if (!Last || aNow < Last || aNow - Last > 600 || distance > 48.f * 48.f || (!aMoving && !Adopted))
        {
            Since = aNow;
            X = aX;
            Y = aY;
            Z = aZ;
        }
        Last = aNow;
        if (Since && aNow - Since >= (Adopted ? 2100u : 4500u) && (Adopted || aMoving))
        {
            Checked = true;
            CheckedAt = aNow;
            return true;
        }
        return false;
    }
};
}
