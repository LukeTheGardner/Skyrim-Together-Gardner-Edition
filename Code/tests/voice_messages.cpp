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

template <class Message> Message Spoken()
{
    Message message{};
    message.ServerId = 0x1234;
    message.SceneId = GameId(3, 0xD50F6);
    message.ScenePhase = 7;
    return message;
}
}

TEST_CASE("What an NPC says arrives with who may say it", "[gardner.voice]")
{
    auto line = Spoken<DialogueRequest>();
    line.OwnershipEpoch = 0xFFFFFFFE;
    line.SoundFilename = "Data\\Sound\\Voice\\Skyrim.esm\\MaleNord\\DialogueGe__00013EDD_1.fuz";
    CheckTrip<ClientMessageFactory>(line);
    auto text = Spoken<SubtitleRequest>();
    text.OwnershipEpoch = 0xFFFFFFFE;
    text.Text = "Let me guess, someone stole your sweetroll.";
    CheckTrip<ClientMessageFactory>(text);

    // A single field makes a difference.
    CheckTrip<ClientMessageFactory>([] { SubtitleRequest msg; msg.MenuSpeaker = true; return msg; }());
    CheckTrip<ClientMessageFactory>([] { SubtitleRequest msg; msg.OwnershipEpoch = 5; return msg; }());
    CheckTrip<ClientMessageFactory>([] { DialogueRequest msg; msg.MenuSpeaker = true; return msg; }());
}

TEST_CASE("The other games learn that somebody talks to a player", "[gardner.voice]")
{
    auto line = Spoken<NotifyDialogue>();
    line.SoundFilename = "Data\\Sound\\Voice\\Skyrim.esm\\MaleNord\\DialogueGe__00013EDD_1.fuz";
    CheckTrip<ServerMessageFactory>(line);
    auto text = Spoken<NotifySubtitle>();
    text.Text = "Let me guess, someone stole your sweetroll.";
    CheckTrip<ServerMessageFactory>(text);
    CheckTrip<ServerMessageFactory>([] { NotifyDialogue msg; msg.MenuSpeaker = true; return msg; }());
    CheckTrip<ServerMessageFactory>([] { NotifySubtitle msg; msg.MenuSpeaker = true; return msg; }());
    CheckTrip<ServerMessageFactory>([] { NotifyDialogue msg; msg.Apart = true; return msg; }());
    CheckTrip<ServerMessageFactory>([] { NotifySubtitle msg; msg.Apart = true; return msg; }());
}
