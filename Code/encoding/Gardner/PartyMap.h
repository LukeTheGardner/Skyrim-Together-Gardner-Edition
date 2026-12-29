#pragma once

#include <Gardner/Motion.h>
#include <Structs/GameId.h>
#include <Structs/Vector3_NetQuantize.h>
#include <array>
#include <cmath>
#include <cstdint>

namespace Gardner::PartyMap
{
// A pin and a live sample are separate channels. A clear preserves the
// permission to publish the next pin, while switching sharing off revokes it.
inline constexpr uint32_t Pins = 1, Locations = 2, Both = 3, Clear = 4;

struct Point
{
    GameId Space{};
    Vector3_NetQuantize Position{};
    bool Interior{};

    bool Valid() const noexcept
    {
        return Space.BaseId && Space.BaseId <= 0xffffff && Space.ModId < 0xffff &&
               ValidPose(Position.x, Position.y, Position.z, 0.f, 0.f, 0.f);
    }

    bool operator==(const Point& rhs) const noexcept
    {
        return Space == rhs.Space && (!Space || (Position == rhs.Position && Interior == rhs.Interior));
    }
};

struct Member
{
    uint64_t Membership{}, Sample{};
    uint32_t Player{}, Slot{};
    Point Pin{}, Live{};
    bool operator==(const Member&) const = default;
};

struct Publication
{
    uint64_t Sequence{};
    uint32_t Mode{};
    Point Pin{};

    bool Configure(uint64_t sequence, uint32_t mode) noexcept
    {
        if (sequence <= Sequence || mode > Clear)
            return false;
        Sequence = sequence;
        if (mode != Clear)
            Mode = mode;
        if (mode == Clear || !(Mode & Pins))
            Pin = {};
        return true;
    }

    bool Place(uint64_t sequence, const Point& point) noexcept
    {
        if (!(Mode & Pins) || sequence <= Sequence || point.Interior || !point.Valid())
            return false;
        Sequence = sequence;
        Pin = point;
        return true;
    }
};

using Peers = std::array<Member, 2>;

inline bool ValidFrame(const Peers& peers, uint32_t self, uint64_t membership, uint32_t mode, uint64_t tick) noexcept
{
    for (const auto& peer : peers)
    {
        if (!peer.Player)
        {
            if (peer.Membership || peer.Pin.Space || peer.Live.Space || peer.Sample)
                return false;
            continue;
        }
        if (peer.Player == self || !peer.Membership || peer.Membership == membership || peer.Slot >= 3 ||
            (!peer.Pin.Space && !peer.Live.Space))
            return false;
        if (peer.Pin.Space && (!(mode & Pins) || peer.Pin.Interior || !peer.Pin.Valid()))
            return false;
        if (peer.Live.Space && (!(mode & Locations) || !peer.Live.Valid() || !peer.Sample ||
                               peer.Sample > tick || tick - peer.Sample > 2000))
            return false;
    }
    const auto& a = peers[0];
    const auto& b = peers[1];
    return !a.Player || !b.Player || (a.Player != b.Player && a.Membership != b.Membership && a.Slot != b.Slot);
}

// Skyrim exterior north is +Y. Compass bearings use actor facing, not the
// camera, so turning the free camera never suggests the actor moved.
inline float Bearing(float dx, float dy, float yaw) noexcept
{
    return std::remainder(std::atan2(dx, dy) - yaw, 6.28318530718f);
}
}
