#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <limits>
#include <StringCache.h>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Gardner/Ride.h>
#include <catch2/catch.hpp>

namespace
{


template <class Factory, class Message>
void CheckRideWire(const Message& source)
{
    TiltedPhoques::Buffer bytes(512);
    TiltedPhoques::Buffer::Writer writer(&bytes);
    source.Serialize(writer);
    TiltedPhoques::Buffer::Reader reader(&bytes);
    const Factory factory;
    auto decoded = factory.Extract(reader);
    REQUIRE(decoded);
    REQUIRE(decoded->GetOpcode() == source.GetOpcode());
    REQUIRE(static_cast<const Message&>(*decoded) == source);
}

}

TEST_CASE("A seat lease belongs to one pair and a fresh mounted authority", "[gardner][ride]")
{
    using namespace Gardner;
    Seat seat{12345678901234ull, 51, 52, 1, 4, 5, 0, 2, 6, 9, 11};
    SeatLease lease{seat, 100, 100, 0};
    REQUIRE_FALSE(lease.Receive(seat, RideOp::Join, 5, 51, 101));
    REQUIRE_FALSE(lease.Receive(seat, RideOp::Join, 6, 42, 101));
    auto stale = seat;
    --stale.Authority;
    REQUIRE_FALSE(lease.Receive(stale, RideOp::Join, 6, 52, 102));
    REQUIRE(lease.Receive(seat, RideOp::Join, 6, 52, 1100));
    REQUIRE_FALSE(lease.Receive(seat, RideOp::Join, 6, 52, 1101));
    REQUIRE(lease.Receive(seat, RideOp::Heartbeat, 5, 51, 3100));
    REQUIRE(lease.Active(4599));
    REQUIRE_FALSE(lease.Active(4600));
    REQUIRE_FALSE(lease.Receive(seat, RideOp::Heartbeat, 6, 52, 4601));
    REQUIRE_FALSE(lease.Active(310));
    float x{}, y{};
    REQUIRE(SeatProjection(100.f, 100.f, 20.f, 0.f, x, y));
    REQUIRE(x == 100.f);
    REQUIRE(y == 55.f);
    REQUIRE_FALSE(SeatProjection(0.f, 0.f, 0.f, std::numeric_limits<float>::quiet_NaN(), x, y));
    // Seen from the horse the previewed seat is always 45 units behind it, whichever way it faces.
    for (const float yaw : {0.f, 1.f, 2.5f, 4.f, 6.2f})
    {
        REQUIRE(SeatProjection(100.f, 100.f, 20.f, yaw, x, y));
        const auto seat = FromHorse(x - 100.f, y - 100.f, 7.f, yaw);
        REQUIRE(seat.Forward == Approx(-45.f).margin(0.01));
        REQUIRE(seat.Right == Approx(0.f).margin(0.01));
        REQUIRE(seat.Up == 7.f);
    }
    // Facing north, east is on the right.
    REQUIRE(FromHorse(10.f, 0.f, 0.f, 0.f).Right == 10.f);
    RequestRideSeat request;
    request.Op = RideOp::Join;
    request.Seat = seat;
    request.Sequence = 21;
    CheckRideWire<ClientMessageFactory>(request);
    NotifyRideSeat notify;
    notify.Op = RideOp::Preview;
    notify.Seat = seat;
    CheckRideWire<ServerMessageFactory>(notify);
}
