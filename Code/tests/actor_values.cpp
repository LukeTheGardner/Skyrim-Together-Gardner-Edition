#include <TiltedCore/Stl.hpp>
#include <TiltedCore/Allocator.hpp>
#include <TiltedCore/Buffer.hpp>
#include <TiltedCore/Serialization.hpp>
#include <TiltedCore/Platform.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <limits>
#include <optional>
#include <StringCache.h>
#include <Messages/ClientMessageFactory.h>
#include <Messages/ServerMessageFactory.h>
#include <Messages/NotifyInventoryChanges.h>
#include <Messages/RequestInventoryChanges.h>
#include <Gardner/ActorValuePolicy.h>
#include <catch2/catch.hpp>

namespace
{
using TiltedPhoques::Buffer;
using TiltedPhoques::Serialization;
namespace AV = Gardner::ActorValuePolicy;

template <class Factory, class Message>
auto DecodeValues(const Message& source)
{
    Buffer data(8192);
    Buffer::Writer writer(&data);
    source.Serialize(writer);
    Buffer::Reader reader(&data);
    return Factory{}.Extract(reader);
}

template <class Factory, class Message>
void CheckDelta()
{
    Message msg;
    msg.Id = 48;
    msg.OwnershipEpoch = 23;
    msg.Values[24] = 42.5f;
    msg.Values[163] = -37.f;
    const auto good = DecodeValues<Factory>(msg);
    REQUIRE(good);
    REQUIRE(static_cast<const Message&>(*good).Values == msg.Values);
    msg.Values[164] = 1.f;
    REQUIRE_FALSE(DecodeValues<Factory>(msg));
    msg.Values.erase(164);
    msg.Values[25] = std::numeric_limits<float>::quiet_NaN();
    REQUIRE_FALSE(DecodeValues<Factory>(msg));
}
}

TEST_CASE("The server hears whether only the sender's own body holds something", "[inventory]")
{
    RequestInventoryChanges request;
    request.ServerId = 95;
    request.OwnershipEpoch = 42;
    request.Sequence = 7;
    request.Item.BaseId = GameId(0, 0x12EB7);
    request.Item.Count = 1;
    for (const bool own : {false, true})
        for (const bool update : {false, true})
            for (const bool deposit : {false, true})
            {
                request.Private = own;
                request.UpdateClients = update;
                request.Deposit = deposit;
                const auto read = DecodeValues<ClientMessageFactory>(request);
                REQUIRE(read);
                const auto& heard = static_cast<const RequestInventoryChanges&>(*read);
                REQUIRE((heard == request && heard.Private == own && heard.UpdateClients == update && heard.Deposit == deposit));
                request.Private = !own;
                REQUIRE_FALSE(heard == request);
                request.Private = own;
                request.Deposit = !deposit;
                REQUIRE_FALSE(heard == request);
            }
}

TEST_CASE("Whoever is refused hears whether they had put it in themselves", "[inventory]")
{
    NotifyInventoryChanges notify;
    notify.ServerId = 95;
    notify.OwnershipEpoch = 42;
    notify.Sequence = 7;
    notify.Item.BaseId = GameId(0, 0x12EB7);
    notify.Item.Count = 1;
    for (const bool conflict : {false, true})
        for (const bool deposit : {false, true})
        {
            notify.Conflict = conflict;
            notify.Deposit = deposit;
            const auto read = DecodeValues<ServerMessageFactory>(notify);
            REQUIRE(read);
            const auto& heard = static_cast<const NotifyInventoryChanges&>(*read);
            REQUIRE((heard == notify && heard.Conflict == conflict && heard.Deposit == deposit));
            notify.Deposit = !deposit;
            REQUIRE_FALSE(heard == notify);
        }
}

TEST_CASE("Maximum health participates in equality and reconstructed actor values", "[gardner.values]")
{
    ActorValues sample;
    sample.ActorValuesList[24] = 27.f;
    sample.ActorMaxValuesList[24] = 127.f;
    auto other = sample;
    other.ActorMaxValuesList[24] = 228.f;
    REQUIRE(sample != other);
    REQUIRE_FALSE(other == sample);

    AssignCharacterRequest assignment;
    assignment.Position = glm::vec3(0.f);
    assignment.Rotation.x = assignment.Rotation.y = 0.f;
    assignment.CurrentActorData.InitialActorValues = sample;
    auto request = DecodeValues<ClientMessageFactory>(assignment);
    REQUIRE(request);
    REQUIRE(static_cast<const AssignCharacterRequest&>(*request).CurrentActorData.InitialActorValues == sample);

    AssignCharacterResponse response;
    response.Position = glm::vec3(0.f);
    response.AllActorValues = sample;
    auto assigned = DecodeValues<ServerMessageFactory>(response);
    REQUIRE(assigned);
    REQUIRE(static_cast<const AssignCharacterResponse&>(*assigned).AllActorValues == sample);

    auto& coins = response.Taken.Entries.emplace_back();
    coins.BaseId = GameId(0, 0xF);
    coins.Count = 9;
    const auto searched = DecodeValues<ServerMessageFactory>(response);
    REQUIRE(searched);
    REQUIRE(static_cast<const AssignCharacterResponse&>(*searched) == response);
    coins.Count = 0; // their own ones
    REQUIRE(static_cast<const AssignCharacterResponse&>(*DecodeValues<ServerMessageFactory>(response)) == response);
    REQUIRE_FALSE(static_cast<const AssignCharacterResponse&>(*assigned) == response);

    CharacterSpawnRequest spawn;
    spawn.Position = glm::vec3(0.f);
    spawn.Rotation.x = spawn.Rotation.y = 0.f;
    spawn.InitialActorValues = sample;
    auto spawned = DecodeValues<ServerMessageFactory>(spawn);
    REQUIRE(spawned);
    REQUIRE(static_cast<const CharacterSpawnRequest&>(*spawned).InitialActorValues == sample);

    NotifyOwnershipTransfer transfer;
    transfer.CurrentActorData.InitialActorValues = sample;
    transfer.CurrentActorData.IsWeaponDrawn = true;
    auto adopted = DecodeValues<ServerMessageFactory>(transfer);
    REQUIRE(adopted);
    REQUIRE(static_cast<const NotifyOwnershipTransfer&>(*adopted).CurrentActorData == transfer.CurrentActorData);

    sample.ActorMaxValuesList[164] = 90.f;
    assignment.CurrentActorData.InitialActorValues = response.AllActorValues = spawn.InitialActorValues =
        transfer.CurrentActorData.InitialActorValues = sample;
    REQUIRE_FALSE(DecodeValues<ClientMessageFactory>(assignment));
    REQUIRE_FALSE(DecodeValues<ServerMessageFactory>(response));
    REQUIRE_FALSE(DecodeValues<ServerMessageFactory>(spawn));
    REQUIRE_FALSE(DecodeValues<ServerMessageFactory>(transfer));
}

TEST_CASE("Current and maximum value batches reject invalid suffixes in both directions", "[gardner.values]")
{
    CheckDelta<ClientMessageFactory, RequestActorValueChanges>();
    CheckDelta<ClientMessageFactory, RequestActorMaxValueChanges>();
    CheckDelta<ServerMessageFactory, NotifyActorValueChanges>();
    CheckDelta<ServerMessageFactory, NotifyActorMaxValueChanges>();

    AV::List values;
    for (uint32_t key = 0; key < AV::Count; ++key)
        values[key] = static_cast<float>(key) - 64.f;
    REQUIRE(AV::Valid(values));
    values[AV::Count] = 0.f;
    REQUIRE_FALSE(AV::Valid(values));
}

TEST_CASE("No list carries what a quest or a talk of one save remembers about somebody", "[gardner.values]")
{
    // A rented room, a companion who was told to wait, a bribe, and an NPC who is no longer aggressive
    ActorValues sample;
    for (const uint32_t personal : {76u, 95u, 90u, 0u})
        sample.ActorValuesList[personal] = sample.ActorMaxValuesList[personal] = 1.f;
    sample.ActorValuesList[24] = 27.f;
    sample.ActorMaxValuesList[24] = 127.f;
    const auto clean = [](const ActorValues& acValues)
    {
        return acValues.Valid() && acValues.ActorValuesList.size() == 1 && acValues.ActorValuesList.at(24) == 27.f &&
               acValues.ActorMaxValuesList.size() == 1 && acValues.ActorMaxValuesList.at(24) == 127.f;
    };

    AssignCharacterRequest assignment;
    assignment.Position = glm::vec3(0.f);
    assignment.Rotation.x = assignment.Rotation.y = 0.f;
    assignment.CurrentActorData.InitialActorValues = sample;
    const auto request = DecodeValues<ClientMessageFactory>(assignment);
    REQUIRE(request);
    REQUIRE(clean(static_cast<const AssignCharacterRequest&>(*request).CurrentActorData.InitialActorValues));

    AssignCharacterResponse response;
    response.Position = glm::vec3(0.f);
    response.AllActorValues = sample;
    const auto assigned = DecodeValues<ServerMessageFactory>(response);
    REQUIRE(assigned);
    REQUIRE(clean(static_cast<const AssignCharacterResponse&>(*assigned).AllActorValues));

    CharacterSpawnRequest spawn;
    spawn.Position = glm::vec3(0.f);
    spawn.Rotation.x = spawn.Rotation.y = 0.f;
    spawn.InitialActorValues = sample;
    const auto spawned = DecodeValues<ServerMessageFactory>(spawn);
    REQUIRE(spawned);
    REQUIRE(clean(static_cast<const CharacterSpawnRequest&>(*spawned).InitialActorValues));

    NotifyOwnershipTransfer transfer;
    transfer.CurrentActorData.InitialActorValues = sample;
    const auto adopted = DecodeValues<ServerMessageFactory>(transfer);
    REQUIRE(adopted);
    REQUIRE(clean(static_cast<const NotifyOwnershipTransfer&>(*adopted).CurrentActorData.InitialActorValues));

    RequestActorValueChanges change;
    change.Id = 48;
    change.OwnershipEpoch = 23;
    change.Values[73] = change.Values[24] = 10.f;
    const auto changed = DecodeValues<ClientMessageFactory>(change);
    REQUIRE(changed);
    REQUIRE(static_cast<const RequestActorValueChanges&>(*changed).Values.size() == 1);
}

TEST_CASE("Failed maximum samples leave neither a valid prefix nor a stale reused baseline", "[gardner.values]")
{
    ActorValues sample;
    sample.ActorValuesList[42] = 99.f;
    sample.ActorMaxValuesList[42] = 199.f;
    const auto reject = [&](uint64_t count, uint64_t key, float value)
    {
        Buffer data(96);
        Buffer::Writer writer(&data);
        Serialization::WriteVarInt(writer, 1);
        Serialization::WriteVarInt(writer, 24);
        Serialization::WriteFloat(writer, 90.f);
        Serialization::WriteVarInt(writer, count);
        Serialization::WriteVarInt(writer, 24);
        Serialization::WriteFloat(writer, 100.f);
        Serialization::WriteVarInt(writer, key);
        Serialization::WriteFloat(writer, value);
        Buffer::Reader reader(&data);
        sample.Deserialize(reader);
        REQUIRE_FALSE(sample.Valid());
        REQUIRE(sample.ActorValuesList.empty());
        REQUIRE(sample.ActorMaxValuesList.empty());
    };
    reject(2, 24, 5.f);
    reject(2, 0x100000019ULL, 5.f);
    reject(2, 25, std::numeric_limits<float>::infinity());
    reject(165, 25, 5.f);

    // The reader must not manufacture a complete trailing float.
    Buffer data(64);
    Buffer::Writer writer(&data);
    Serialization::WriteVarInt(writer, 1);
    Serialization::WriteVarInt(writer, 24);
    Serialization::WriteFloat(writer, 5.f);
    Buffer shortBody(data.GetData(), writer.Size() - 1);
    Buffer::Reader shortReader(&shortBody);
    AV::List values;
    REQUIRE_FALSE(AV::Read(shortReader, values));
    REQUIRE(values.empty());

    Serialization::WriteVarInt(writer, 0);
    Buffer::Reader ready(&data);
    sample.Deserialize(ready);
    REQUIRE(sample.Valid());
    REQUIRE(sample.ActorValuesList.at(24) == 5.f);
    REQUIRE(sample.ActorMaxValuesList.empty());
}
