#include <Messages/NotifyHealthChangeBroadcast.h>

void NotifyHealthChangeBroadcast::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Id);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);
    Serialization::WriteVarInt(aWriter, Sequence);
    Serialization::WriteFloat(aWriter, DeltaHealth);
    Serialization::WriteBool(aWriter, DirectPlayerHit);
    if (DirectPlayerHit)
        Serialization::WriteVarInt(aWriter, AttackerPlayerId);
}

void NotifyHealthChangeBroadcast::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    Id = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Sequence = Serialization::ReadVarInt(aReader);
    DeltaHealth = Serialization::ReadFloat(aReader);
    DirectPlayerHit = Serialization::ReadBool(aReader);
    AttackerPlayerId = DirectPlayerHit ? (Serialization::ReadVarInt(aReader) & 0xFFFFFFFF) : 0;
}
