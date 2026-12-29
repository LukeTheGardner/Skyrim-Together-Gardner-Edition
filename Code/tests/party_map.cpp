#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <limits>
#include <string_view>
#include <StringCache.h>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Gardner/Compass.h>
#include <Gardner/PartyMap.h>
#include <catch2/catch.hpp>

namespace
{
namespace PM = Gardner::PartyMap;

template <class Factory, class Message>
void CheckWaypointWire(const Message& source)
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

PM::Point PointAt(float x)
{
    PM::Point point;
    point.Space = GameId(0, 60);
    point.Position = glm::vec3(x, -32.f, 20.f);
    return point;
}
}

TEST_CASE("A pin is explicit, independent, bounded and cannot return after a clear", "[gardner.map]")
{
    PM::Publication a, b;
    REQUIRE_FALSE(a.Place(1, PointAt(100)));
    REQUIRE(a.Configure(1, PM::Both));
    REQUIRE(b.Configure(1, PM::Pins));
    REQUIRE_FALSE(a.Place(2, PointAt(1048576.f)));
    REQUIRE_FALSE(a.Place(2, PointAt(std::numeric_limits<float>::quiet_NaN())));
    REQUIRE_FALSE(a.Place(2, PointAt(-std::numeric_limits<float>::infinity())));
    auto inside = PointAt(100);
    inside.Interior = true;
    REQUIRE_FALSE(a.Place(2, inside));
    REQUIRE(a.Place(2, PointAt(-1048575.f)));
    REQUIRE(b.Place(2, PointAt(100)));
    REQUIRE(a.Configure(3, PM::Clear));
    REQUIRE_FALSE(a.Pin.Space);
    REQUIRE_FALSE(a.Place(2, PointAt(333)));
    REQUIRE_FALSE(a.Configure(2, PM::Both));
    REQUIRE(a.Place(4, PointAt(120)));
    REQUIRE(a.Configure(5, PM::Locations));
    REQUIRE_FALSE(a.Pin.Space);
    REQUIRE_FALSE(a.Place(6, PointAt(100)));
    REQUIRE(b.Pin == PointAt(100));
    REQUIRE_FALSE(b.Configure(10, 99));
}

TEST_CASE("Party frames have at most two distinct peers and fresh live positions", "[gardner.map]")
{
    PM::Peers peers{};
    const auto valid = [&] { return PM::ValidFrame(peers, 1, 10, PM::Both, 4000); };
    REQUIRE(valid());
    auto& a = peers[0];
    a.Player = 2;
    a.Membership = 11;
    a.Pin = PointAt(123);
    REQUIRE(valid());
    auto& b = peers[1];
    b = a;
    REQUIRE_FALSE(valid());
    b.Player = 3;
    b.Membership = 12;
    REQUIRE_FALSE(valid());
    b.Slot = 2;
    REQUIRE(valid());
    b.Live = PointAt(456);
    b.Live.Interior = true;
    REQUIRE_FALSE(valid());
    b.Sample = 1999;
    REQUIRE_FALSE(valid());
    b.Sample = 4001;
    REQUIRE_FALSE(valid());
    b.Sample = 2000;
    REQUIRE(valid());
    REQUIRE_FALSE(PM::ValidFrame(peers, 1, 10, PM::Pins, 4000));
    REQUIRE_FALSE(PM::ValidFrame(peers, 1, 10, PM::Locations, 4000));
    b.Membership = 10;
    REQUIRE_FALSE(valid());
    b.Membership = 12;
    b.Player = 1;
    REQUIRE_FALSE(valid());
    REQUIRE(std::abs(PM::Bearing(0, 5, 0)) < .001f);
    REQUIRE(std::abs(PM::Bearing(5, 0, 1.5707963f)) < .001f);
    REQUIRE(std::abs(PM::Bearing(-5, 0, 4.712389f)) < .001f);
}

TEST_CASE("Every small world has its place on the map of the land around it", "[gardner.map]")
{
    REQUIRE(std::ranges::is_sorted(PM::Charts, std::less<>{}, &PM::Chart::World));
    const auto near = [](uint32_t aWorld, float aX, float aY, float aToX, float aToY)
    {
        const auto spot = PM::OnMap(aWorld, aX, aY, 0.f);
        return spot && spot->Land == PM::Tamriel && std::hypot(spot->X - aToX, spot->Y - aToY) < 7000.f;
    };
    // Ways out of a place, and where the door they lead to stands in Skyrim
    REQUIRE(near(0x1A26F, 19367.f, -7433.f, 19312.f, -7424.f));
    REQUIRE(near(0x37EDF, -60257.f, 103987.f, -59712.f, 103656.f));
    REQUIRE(near(0x1FAE2, 2374.f, -3115.f, -37242.f, -37802.f));
    REQUIRE(near(0x20BFE, 145454.f, -68096.f, 31731.f, -106978.f));
    REQUIRE(near(0x2B101, -117817.f, 20129.f, -118031.f, 19005.f));
    REQUIRE(near(0x2C965, 107270.f, -43036.f, 104760.f, -44467.f));
    REQUIRE(near(0x35699, 139936.f, -1888.f, -132812.f, 6075.f));
    REQUIRE(near(0x20048C7, 1038.f, -6155.f, -12724.f, -96504.f));
    REQUIRE(near(0x3C, 5.f, 6.f, 5.f, 6.f));
    REQUIRE_FALSE(PM::OnMap(0x2EE41, 0.f, 0.f, 0.f));
    REQUIRE_FALSE(PM::OnMap(0x401C0B2, 0.f, 0.f, 0.f));
    REQUIRE(PM::OnMap(0x4000800, 1.f, 2.f, 3.f)->Land == PM::Solstheim);
    REQUIRE(PM::LandOf(0x16BB4) == PM::Tamriel);
    REQUIRE(PM::LandOf(0x5001234) == 0x5001234);
    REQUIRE(PM::LandOf(0) == 0);
    REQUIRE(std::string_view(PM::Toward(0.f, 5.f)) == "north");
    REQUIRE(std::string_view(PM::Toward(5.f, 5.f)) == "north-east");
    REQUIRE(std::string_view(PM::Toward(5.f, -.5f)) == "east");
    REQUIRE(std::string_view(PM::Toward(-.1f, -5.f)) == "south");
    REQUIRE(std::string_view(PM::Toward(-5.f, 5.f)) == "north-west");
}

TEST_CASE("The way to a friend is the one that this place's compass shows", "[gardner.map]")
{
    const auto to = [](PM::Stand aHere, PM::Stand aThere, float aDegrees)
    {
        const auto heading = PM::Heading(aHere, aThere);
        return heading && std::abs(std::remainder(*heading - aDegrees * .01745329252f, 6.2831853f)) < .01f;
    };
    // The compass in the Ancestor Glade makes up for the way that place is turned. So a friend in the north is in the north.
    REQUIRE(to({0x20048C7, false, 0.f, 0.f}, {0x3C, false, -15564.8f, -50000.f}, 0.f));
    REQUIRE(to({0x1FAE2, false, 0.f, 0.f}, {0x3C, false, 0.f, -37683.2f}, 90.f));
    REQUIRE(to({0x1A26F, false, 0.f, 0.f}, {0x3C, false, -5000.f, 0.f}, 270.f));
    REQUIRE(to({0x3C, false, 0.f, 0.f}, {0x20048C7, false, 0.f, 0.f}, 189.07f));
    // Both in the same place, which is turned
    REQUIRE(to({0x20048C7, false, 0.f, 0.f}, {0x20048C7, false, 0.f, 500.f}, -228.9f));
    REQUIRE(to({0x165A3, true, 0.f, 0.f}, {0x165A3, true, 0.f, 500.f}, -315.f));
    // Nobody can follow a line to Blackreach or into a house. In the same cavern they can.
    REQUIRE_FALSE(PM::Heading({0x3C, false, 0.f, 0.f}, {0x1EE62, false, 0.f, 0.f}));
    REQUIRE_FALSE(PM::Heading({0x1EE62, false, 0.f, 0.f}, {0x3C, false, 0.f, 0.f}));
    REQUIRE(to({0x1EE62, false, 0.f, 0.f}, {0x1EE62, false, 500.f, 0.f}, 90.f - PM::NorthOf(0x1EE62) * 57.29578f));
    REQUIRE_FALSE(PM::Heading({0x3C, false, 0.f, 0.f}, {0x165A3, true, 500.f, 0.f}));
    REQUIRE_FALSE(PM::Heading({0x3C, false, 0.f, 0.f}, {0x3C, false, 50.f, 50.f}));
}

TEST_CASE("A friend's dot lies on the strip of Skyrim's compass where the game would put a place", "[gardner.map]")
{
    REQUIRE(std::ranges::is_sorted(Gardner::NorthMarks, std::less<>{}, &Gardner::NorthMark::Place));
    REQUIRE(PM::NorthOf(0x3C) == 0.f);
    REQUIRE(std::abs(PM::NorthOf(0x165A3) - 5.497787f) < .001f); // the Bannered Mare
    REQUIRE(PM::NorthOf(0) == 0.f);
    REQUIRE(PM::NorthOf(UINT32_MAX) == 0.f);

    // The numbers of the game's own hudmenu.swf
    PM::Strip strip{-200.75, -1295.75, -200.75, 290.9};
    constexpr float east = 1.5707963f;
    REQUIRE(strip.Valid());
    REQUIRE(std::abs(strip.Place(0.f) - 200.75) < .01); // the letter N
    REQUIRE(std::abs(strip.Place(east / 3.f) - 292.) < .01);
    REQUIRE(std::abs(strip.Place(-east / 3.f) - 109.5) < .01);
    // Turning around moves the strip and leaves the dot on it, until it reaches an edge of the window.
    for (int degrees = -40; degrees <= 40; ++degrees)
    {
        strip.Now = -200.75 - 1095. * (90 + degrees) / 360.;
        REQUIRE(std::abs(strip.Place(east) - (200.75 + 273.75)) < .01);
    }
    strip.Now = -200.75;
    REQUIRE(std::abs(strip.Place(east) + strip.Now - 138.45) < .01);
    REQUIRE(std::abs(strip.Place(-east) + strip.Now + 138.45) < .01);
    // Across north, from both sides
    strip.Now = -200.75 - 1095. * 350. / 360.;
    REQUIRE(std::abs(strip.Place(.17453293f) + strip.Now - 60.8333) < .01);
    strip.Now = -200.75 - 1095. * 10. / 360.;
    REQUIRE(std::abs(strip.Place(-.17453293f) + strip.Now + 60.8333) < .01);

    for (const auto& other : {PM::Strip{}, PM::Strip{0., 50., 0., 40.}, PM::Strip{-200.75, -1295.75, -200.75, 0.}, PM::Strip{-200.75, -1295.75, -200.75, 2000.}})
        REQUIRE_FALSE(other.Valid());
}

TEST_CASE("Map commands and full replacements survive both waypoint factories", "[gardner.map]")
{
    RequestRemoveWaypoint mode;
    mode.Mode = PM::Both;
    mode.Membership = 0x100000003ULL;
    mode.Sequence = 0x200000005ULL;
    CheckWaypointWire<ClientMessageFactory>(mode);
    mode.Mode = PM::Clear;
    CheckWaypointWire<ClientMessageFactory>(mode);
    RequestSetWaypoint pin;
    pin.Membership = mode.Membership;
    pin.Sequence = mode.Sequence + 1;
    pin.WorldSpaceFormID = GameId(12, 60);
    pin.Position = glm::vec3(-1048575, 238, 30);
    CheckWaypointWire<ClientMessageFactory>(pin);
    NotifySetWaypoint frame;
    frame.Membership = mode.Membership;
    frame.Sequence = 0x300000000ULL;
    frame.Acknowledged = pin.Sequence;
    frame.Tick = 0x400000000ULL;
    CheckWaypointWire<ServerMessageFactory>(frame);
    frame.Peers[0] = {mode.Membership + 1, frame.Tick - 100, 100001, 1, PointAt(-321), PointAt(459)};
    frame.Peers[1] = {mode.Membership + 2, frame.Tick - 50, 100002, 2, {}, PointAt(1048575)};
    frame.Peers[1].Live.Interior = true;
    CheckWaypointWire<ServerMessageFactory>(frame);
}
