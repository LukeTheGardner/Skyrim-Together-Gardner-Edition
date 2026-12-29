#include <Messages/NotifyDeathStateChange.h>

void NotifyDeathStateChange::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Id);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);
    Serialization::WriteBool(aWriter, IsDead);
    DeathItems.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, KillerPlayerId);
    Serialization::WriteBool(aWriter, Raised);
    Serialization::WriteVarInt(aWriter, RaiserPlayerId);
}

void NotifyDeathStateChange::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    IsDead = Serialization::ReadBool(aReader);
    DeathItems.Deserialize(aReader);
    KillerPlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Raised = Serialization::ReadBool(aReader);
    RaiserPlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
