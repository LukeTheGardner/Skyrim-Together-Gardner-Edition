#include <Messages/SceneHandoff.h>

void SceneKey::Serialize(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Actor);
    Serialization::WriteVarInt(aWriter, Epoch);
    Serialization::WriteVarInt(aWriter, Sequence);
    Scene.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, Phase);
}

void SceneKey::Deserialize(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Actor = Serialization::ReadVarInt(aReader) & 0xffffffff;
    Epoch = Serialization::ReadVarInt(aReader) & 0xffffffff;
    Sequence = Serialization::ReadVarInt(aReader) & 0xffffffff;
    Scene.Deserialize(aReader);
    Phase = Serialization::ReadVarInt(aReader) & 0xffffffff;
}

void RequestSceneHandoff::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    aWriter.WriteBits(static_cast<uint8_t>(Intent), 8);
    Key.Serialize(aWriter);
}

void RequestSceneHandoff::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ClientMessage::DeserializeRaw(aReader);
    uint64_t intent{};
    aReader.ReadBits(intent, 8);
    Intent = static_cast<SceneIntent>(intent);
    Key.Deserialize(aReader);
}

void NotifySceneOffer::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Key.Serialize(aWriter);
}

void NotifySceneOffer::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);
    Key.Deserialize(aReader);
}
