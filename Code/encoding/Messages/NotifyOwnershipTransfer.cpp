#include <Messages/NotifyOwnershipTransfer.h>

void NotifyOwnershipTransfer::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, ServerId);
    Serialization::WriteVarInt(aWriter, OwnerPlayerId);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);
    CurrentActorData.Serialize(aWriter);
    LeveledNpcPickId.Serialize(aWriter);
    Serialization::WriteBool(aWriter, GuardHit);
    Serialization::WriteBool(aWriter, Attacks);
    Serialization::WriteBool(aWriter, OldFight);
    Serialization::WriteVarInt(aWriter, Victim);
}

void NotifyOwnershipTransfer::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    ServerMessage::DeserializeRaw(aReader);

    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnerPlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    CurrentActorData.Deserialize(aReader);
    if (!CurrentActorData.InitialActorValues.Valid())
        return;
    LeveledNpcPickId.Deserialize(aReader);
    GuardHit = Serialization::ReadBool(aReader);
    Attacks = Serialization::ReadBool(aReader);
    OldFight = Serialization::ReadBool(aReader);
    Victim = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
