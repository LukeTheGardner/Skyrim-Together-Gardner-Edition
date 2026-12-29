#pragma once
#include <cstdint>
#include <cmath>
#include <optional>

namespace Gardner
{
// A reservation can drive a seat projection only. It grants neither actor
// ownership nor permission to move a body or interfere with player input.
enum class RideOp : uint8_t { None, Offer, Join, Heartbeat, Leave, Open, Preview, Closed };
struct Seat
{
    uint64_t Id{}, DriverMember{}, PassengerMember{};
    uint32_t Horse{}, Authority{}, Driver{}, DriverActor{}, DriverEpoch{}, Passenger{}, PassengerActor{}, PassengerEpoch{};
    bool operator==(const Seat&) const noexcept = default;
};

struct SeatLease
{
    Seat Binding{};
    uint64_t Start{}, DriverAt{}, PassengerAt{};
    bool Active(uint64_t now) const noexcept
    {
        return Binding.Id && Start && now >= Start && now - Start < 60000 &&
               DriverAt && now >= DriverAt && now - DriverAt < 3500 &&
               (PassengerAt ? now >= PassengerAt && now - PassengerAt < 3500 : now - Start < 15000);
    }

    bool Receive(const Seat& incoming, RideOp op, uint32_t sender, uint64_t member, uint64_t now) noexcept
    {
        if (!Active(now) || incoming != Binding || !sender || !member)
            return false;
        if (sender == Binding.Driver && member == Binding.DriverMember && op == RideOp::Heartbeat)
            DriverAt = now;
        else if (sender == Binding.Passenger && member == Binding.PassengerMember &&
                 op == (PassengerAt ? RideOp::Heartbeat : RideOp::Join))
            PassengerAt = now;
        else
            return false;
        return true;
    }
};

// Whether a player still sits on the horse they have mounted. Only a look at them can tell that they got off. Whoever falls
// silent, for example under an open map, still sits there.
struct Saddle
{
    static constexpr uint64_t kMounting = 3000; // Nobody is in the saddle at once.
    static constexpr uint64_t kGone = 2000;
    // The same ride is not told again before that. A game asks once a second at most, and one message can take longer than the next.
    static constexpr uint64_t kSameNews = 900;

    uint64_t At{}, OffSince{};

    // What the latest sample since they mounted shows. It is empty if there is none yet, or if it can't tell.
    constexpr void See(std::optional<bool> aSits, uint64_t aNow) noexcept
    {
        if (!aSits)
            return;
        if (*aSits || aNow < At + kMounting)
            OffSince = 0;
        else if (!OffSince)
            OffSince = aNow;
    }
    // Until then nobody else gets the reins, and the horse goes where its rider goes.
    constexpr bool Taken() const noexcept { return !OffSince; }
    // Getting on can take a little longer, and others can still see the horse for so long.
    constexpr bool Over(uint64_t aNow) const noexcept { return OffSince && aNow >= OffSince + kGone; }
};

// A point relative to the horse, turned into its own forward, right and up.
struct SeatOffset
{
    float Forward{}, Right{}, Up{};
};

inline SeatOffset FromHorse(float dx, float dy, float dz, float yaw) noexcept
{
    const float s = std::sin(yaw), c = std::cos(yaw);
    return {dx * s + dy * c, dx * c - dy * s, dz};
}

inline bool SeatProjection(float x, float y, float z, float yaw, float& px, float& py) noexcept
{
    if (!(std::abs(x) < 1048575.f && std::abs(y) < 1048575.f && std::abs(z) < 1048575.f && std::isfinite(yaw)))
        return false;
    // Measurement reference for the preview only. No assumed saddle height.
    px = x - std::sin(yaw) * 45.f;
    py = y - std::cos(yaw) * 45.f;
    return true;
}
}
