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
template <class Factory, class Message> void CheckFactions()
{
    Message sent;
    const auto add = [](auto& aList, uint32_t aId, int8_t aRank)
    {
        auto& entry = aList.emplace_back();
        entry.Id = GameId(0, aId);
        entry.Rank = aRank;
    };
    // Somebody who joined and left, somebody in nothing at all, and a report from before there were owners.
    add(sent.Changes[7].NpcFactions, 0x267EA, 0);
    add(sent.Changes[7].ExtraFactions, 0x1BCC0, -1);
    sent.OwnershipEpochs[7] = 0xFFFFFFFE;
    sent.Changes[0x20003];
    sent.OwnershipEpochs[0x20003] = 1;
    add(sent.Changes[9].ExtraFactions, 0x86EEE, 3);

    TiltedPhoques::Buffer data(1024);
    TiltedPhoques::Buffer::Writer writer(&data);
    sent.Serialize(writer);
    TiltedPhoques::Buffer::Reader reader(&data);
    const auto received = Factory{}.Extract(reader);
    REQUIRE(received);
    REQUIRE(received->GetOpcode() == Message::Opcode);
    const auto& message = static_cast<const Message&>(*received);
    REQUIRE(message == sent);
    REQUIRE(message.OwnershipEpochs.size() == 2);
    REQUIRE_FALSE(message.OwnershipEpochs.contains(9));

    auto other = sent;
    other.OwnershipEpochs[7] = 5;
    REQUIRE_FALSE(other == sent);
}
}

TEST_CASE("The sides that somebody takes travel with the owner's epoch", "[gardner.people]")
{
    CheckFactions<ClientMessageFactory, RequestFactionsChanges>();
    CheckFactions<ServerMessageFactory, NotifyFactionsChanges>();
}
