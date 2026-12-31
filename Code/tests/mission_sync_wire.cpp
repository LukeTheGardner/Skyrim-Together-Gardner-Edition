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
using Gardner::MissionFrame;
using Gardner::MissionRow;

MissionFrame Observation()
{
    MissionFrame frame;
    frame.Membership = 0x100000002ull;
    frame.Epoch = 0x200000003ull;
    frame.Sequence = 0x300000004ull;
    frame.Observed = 0x400000005ull;
    // Synthetic journal contents, including an equal base ID from another plugin.
    frame.Rows.push_back({GameId{0, 0x2610C}, 48, 1, 1, {10, 48}, {20}});
    frame.Rows.push_back({GameId{5, 0x2610C}, 65, 0xFFFFFFFEu, 2, {0, 48, 65}, {0, 65535}});
    return frame;
}

template <class Factory, class Packet>
void CheckPacket(const Packet& aPacket, size_t aExpectedBytes)
{
    TiltedPhoques::Buffer storage(8192);
    TiltedPhoques::Buffer::Writer writer(&storage);
    aPacket.Serialize(writer);
    REQUIRE(writer.GetBytePosition() == aExpectedBytes);
    TiltedPhoques::Buffer exact(storage.GetData(), writer.GetBytePosition());
    TiltedPhoques::Buffer::Reader reader(&exact);
    const auto decoded = Factory{}.Extract(reader);
    REQUIRE(decoded);
    REQUIRE(decoded->GetOpcode() == Packet::Opcode);
    REQUIRE(static_cast<const Packet&>(*decoded) == aPacket);
    REQUIRE(reader.GetBytePosition() == writer.GetBytePosition());
}

template <class Packet>
void CheckPartial(const Packet& aPacket)
{
    TiltedPhoques::Buffer data(1024);
    TiltedPhoques::Buffer::Writer writer(&data);
    aPacket.SerializeRaw(writer);
    for (size_t bytes = 1; bytes < writer.GetBytePosition(); ++bytes)
    {
        CAPTURE(bytes);
        TiltedPhoques::Buffer partial(data.GetData(), bytes);
        TiltedPhoques::Buffer::Reader reader(&partial);
        auto received = aPacket;
        received.DeserializeRaw(reader);
        REQUIRE(received == Packet{});
    }
}

Gardner::RecallAddress Address()
{
    Gardner::RecallAddress address;
    address.Membership = 0x100000001ull;
    address.Epoch = 0x200000002ull;
    address.Nonce = 0x300000003ull;
    address.PeerMembership = 0x400000004ull;
    address.PeerEpoch = 0x500000005ull;
    address.Observed = 0x600000006ull;
    address.PlayerId = 0x80000001u;
    return address;
}

NotifyMissionRecall Reply()
{
    NotifyMissionRecall reply;
    static_cast<Gardner::RecallAddress&>(reply) = Address();
    reply.Step.Quest = GameId{5, 0x2610C};
    reply.Step.Speaker = GameId{0, 0xABC123};
    reply.Step.Before = {0, 10, 48};
    reply.Step.Since = {65};
    return reply;
}
}

TEST_CASE("Mission observations survive both production message factories", "[gardner.mission.wire]")
{
    RequestMissionSync request;
    request.Frame = Observation();
    REQUIRE(request.Frame.Valid());
    CheckPacket<ClientMessageFactory>(request, request.Frame.PayloadBytes() + sizeof(ClientOpcode));

    NotifyMissionSync notify;
    notify.Frame = request.Frame;
    notify.PlayerId = 0x80000001u;
    notify.Recipient = 0x500000006ull;
    CheckPacket<ServerMessageFactory>(notify, notify.Frame.PayloadBytes() + sizeof(ServerOpcode) + 4 + 8);
}

TEST_CASE("The largest mission page fits an 8 KiB buffer", "[gardner.mission.wire]")
{
    NotifyMissionSync notify;
    notify.Frame = Observation();
    notify.PlayerId = 9;
    notify.Recipient = 10;
    notify.Frame.Rows.resize(MissionFrame::kMaxRows);
    uint32_t form = 1;
    for (auto& row : notify.Frame.Rows)
    {
        row.Quest = GameId{1, form++};
        row.Done.clear();
        row.Goals.clear();
        for (uint16_t i = 0; i < MissionRow::kMaxDone; ++i)
            row.Done.push_back(i);
        for (uint16_t i = 0; i < MissionRow::kMaxGoals; ++i)
            row.Goals.push_back(i);
    }
    REQUIRE(notify.Frame.Valid());
    const size_t envelope = sizeof(ServerOpcode) + 4 + 8;
    REQUIRE(notify.Frame.PayloadBytes() + envelope <= 8192);
    CheckPacket<ServerMessageFactory>(notify, notify.Frame.PayloadBytes() + envelope);
    notify.Frame.Rows.back().Done.push_back(65535);
    REQUIRE_FALSE(notify.Frame.Valid());
}

TEST_CASE("A partial mission packet discards any previous snapshot", "[gardner.mission.wire]")
{
    NotifyMissionSync sent;
    sent.Frame = Observation();
    sent.PlayerId = 9;
    sent.Recipient = 10;
    CheckPartial(sent);
    RequestMissionSync request;
    request.Frame = sent.Frame;
    CheckPartial(request);
}

TEST_CASE("Invalid or ambiguous mission rows invalidate the whole page", "[gardner.mission.wire]")
{
    auto frame = Observation();
    SECTION("a duplicate quest") { frame.Rows[1].Quest = frame.Rows.front().Quest; }
    SECTION("an unrepresentable plugin") { frame.Rows.front().Quest.ModId = 0x10000; }
    SECTION("a plugin without a quest") { frame.Rows.back().Quest.BaseId = 0; }
    SECTION("a duplicate stage") { frame.Rows.back().Done = {48, 48}; }
    SECTION("out-of-order objectives") { frame.Rows.front().Goals = {20, 10}; }
    SECTION("unknown flags") { frame.Rows.back().Flags = MissionRow::kFlagMask + 1; }
    SECTION("a missing timestamp") { frame.Observed = 0; }
    SECTION("an empty page") { frame.Rows.clear(); }
    REQUIRE_FALSE(frame.Valid());
    TiltedPhoques::Buffer data(1024);
    TiltedPhoques::Buffer::Writer writer(&data);
    frame.Serialize(writer);
    TiltedPhoques::Buffer::Reader reader(&data);
    auto decoded = Observation();
    decoded.Deserialize(reader);
    REQUIRE(decoded == MissionFrame{});
}

TEST_CASE("Forwarding a mission observation cannot renew its clock", "[gardner.mission.wire]")
{
    auto frame = Observation();
    REQUIRE(frame.Timely(frame.Observed + MissionFrame::kMaxAge));
    REQUIRE_FALSE(frame.Timely(frame.Observed + MissionFrame::kMaxAge + 1));
    REQUIRE(frame.Timely(frame.Observed - MissionFrame::kMaxLead));
    REQUIRE_FALSE(frame.Timely(frame.Observed - MissionFrame::kMaxLead - 1));
    REQUIRE_FALSE(frame.Timely(0));
    frame.Observed = UINT64_MAX;
    REQUIRE_FALSE(frame.Timely(1));
    frame.Observed = 1;
    REQUIRE_FALSE(frame.Timely(UINT64_MAX));
    frame.Observed = 0;
    REQUIRE_FALSE(frame.Timely(1));
}

TEST_CASE("Mission recall preserves both save identities and the original age", "[gardner.mission.wire]")
{
    const auto reply = Reply();
    RequestMissionRecall request;
    static_cast<Gardner::RecallAddress&>(request) = Address();
    request.Quest = reply.Step.Quest;
    request.Stage = reply.Step.Since.front();
    REQUIRE(request.Valid());
    REQUIRE(reply.Valid());
    CheckPacket<ClientMessageFactory>(request, 60);
    CheckPacket<ServerMessageFactory>(reply, 66 + 2 * reply.Step.Before.size());
    CheckPartial(request);
    CheckPartial(reply);
    REQUIRE(request.Timely(request.Observed + MissionFrame::kMaxAge));
    REQUIRE_FALSE(reply.Timely(request.Observed + MissionFrame::kMaxAge + 1));
    request.PeerMembership = request.Membership;
    REQUIRE_FALSE(request.Valid());
}

TEST_CASE("Mission recall cannot turn a different kind of step into a single report", "[gardner.mission.wire]")
{
    auto reply = Reply();
    SECTION("an acceptance") { reply.Step.Accepted = true; }
    SECTION("an earlier observation") { reply.Step.Late = true; }
    SECTION("a different run") { reply.Step.Round = 2; }
    SECTION("a new objective") { reply.Step.Goals = {10}; }
    SECTION("a missing speaker") { reply.Step.Speaker = {}; }
    SECTION("a duplicate stage") { reply.Step.Since = {48}; }
    SECTION("two new stages") { reply.Step.Since = {65, 80}; }
    SECTION("an empty request token") { reply.Nonce = 0; }
    REQUIRE_FALSE(reply.Valid());
    TiltedPhoques::Buffer data(1024);
    TiltedPhoques::Buffer::Writer writer(&data);
    reply.SerializeRaw(writer);
    TiltedPhoques::Buffer::Reader reader(&data);
    auto received = Reply();
    received.DeserializeRaw(reader);
    REQUIRE(received == NotifyMissionRecall{});
}
