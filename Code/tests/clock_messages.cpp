#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <optional>
#include <StringCache.h>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <catch2/catch.hpp>

namespace
{
// Through the factory, as the server and the games receive it.
template <class Factory, class Message> void CheckTrip(const Message& acSent)
{
    TiltedPhoques::Buffer data(1024);
    TiltedPhoques::Buffer::Writer writer(&data);
    acSent.Serialize(writer);
    TiltedPhoques::Buffer::Reader reader(&data);
    const auto received = Factory{}.Extract(reader);
    REQUIRE(received);
    REQUIRE(received->GetOpcode() == Message::Opcode);
    REQUIRE(static_cast<const Message&>(*received) == acSent);
    REQUIRE_FALSE(static_cast<const Message&>(*received) == Message{});
}

TimeModel Evening()
{
    TimeModel time;
    time.TimeScale = 12.5f;
    time.Time = 21.75f;
    time.Year = 201;
    time.Month = 11;
    time.Day = 31;
    return time;
}

// Later than a server that has been up for some weeks
constexpr uint64_t kTick = 0x1FFFFFFFFull;
}

TEST_CASE("A world's clock arrives with its moment and with who lives by it", "[gardner.clock]")
{
    ServerTimeSettings told;
    told.timeModel = Evening();
    told.Tick = kTick;
    CheckTrip<ServerMessageFactory>(told);
    auto other = told;
    other.Alone = true;
    CheckTrip<ServerMessageFactory>(other);
    REQUIRE(other != told);
    other = told;
    ++other.Tick;
    REQUIRE(other != told);

    // Every part of it counts, also if nothing else differs.
    CheckTrip<ServerMessageFactory>([] { ServerTimeSettings msg; msg.Alone = true; return msg; }());
    CheckTrip<ServerMessageFactory>([] { ServerTimeSettings msg; msg.Tick = 1; return msg; }());

    RequestPlayerTimeUpdate own;
    own.PlayerTime = Evening();
    own.Tick = kTick;
    CheckTrip<ClientMessageFactory>(own);
    auto later = own;
    later.PlayerTime.Time = 21.8f;
    REQUIRE_FALSE(later == own);
    CheckTrip<ClientMessageFactory>([] { RequestPlayerTimeUpdate msg; msg.Tick = 1; return msg; }());
}

TEST_CASE("A wait together is asked for and answered", "[gardner.clock]")
{
    RequestTimeSkip asked;
    asked.Hours = 7.5f;
    asked.Tick = kTick;
    CheckTrip<ClientMessageFactory>(asked);
    CheckTrip<ClientMessageFactory>([] { RequestTimeSkip msg; msg.Hours = 24.f; return msg; }());
    CheckTrip<ClientMessageFactory>([] { RequestTimeSkip msg; msg.Tick = 1; return msg; }());

    NotifyTimeSkip answer;
    answer.Hours = 7.5f;
    answer.ReadyCount = 2;
    answer.RequiredCount = 3;
    answer.Missing = {7, 0xFFFFFFFE};
    answer.Tick = kTick;
    CheckTrip<ServerMessageFactory>(answer);
    CheckTrip<ServerMessageFactory>([] { NotifyTimeSkip msg; msg.Hours = 1.f; return msg; }());
    CheckTrip<ServerMessageFactory>([] { NotifyTimeSkip msg; msg.ReadyCount = 1; return msg; }());
    CheckTrip<ServerMessageFactory>([] { NotifyTimeSkip msg; msg.RequiredCount = 1; return msg; }());
    CheckTrip<ServerMessageFactory>([] { NotifyTimeSkip msg; msg.Missing = {1}; return msg; }());
    CheckTrip<ServerMessageFactory>([] { NotifyTimeSkip msg; msg.Tick = 1; return msg; }());
}
