#include <Messages/AssignCharacterResponse.h>

void AssignCharacterResponse::SerializeRaw(TiltedPhoques::Buffer::Writer& aWriter) const noexcept
{
    Serialization::WriteVarInt(aWriter, Cookie);
    Serialization::WriteVarInt(aWriter, ServerId);
    Serialization::WriteVarInt(aWriter, PlayerId);
    Position.Serialize(aWriter);
    CellId.Serialize(aWriter);
    WorldSpaceId.Serialize(aWriter);
    AllActorValues.Serialize(aWriter);
    CurrentInventory.Serialize(aWriter);
    ActionsToReplay.Serialize(aWriter);
    Serialization::WriteVarInt(aWriter, OwnershipEpoch);
    Serialization::WriteBool(aWriter, Owner);
    Serialization::WriteBool(aWriter, IsDead);
    Serialization::WriteBool(aWriter, DiedInSession);
    Serialization::WriteBool(aWriter, IsWeaponDrawn);
    Serialization::WriteBool(aWriter, Elsewhere);
    LeveledNpcPickId.Serialize(aWriter);
    Taken.Serialize(aWriter);
    Serialization::WriteBool(aWriter, Beside);
    Serialization::WriteBool(aWriter, Fell);
    Serialization::WriteVarInt(aWriter, KillerPlayerId);
}

void AssignCharacterResponse::DeserializeRaw(TiltedPhoques::Buffer::Reader& aReader) noexcept
{
    Cookie = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    ServerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    PlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Position.Deserialize(aReader);
    CellId.Deserialize(aReader);
    WorldSpaceId.Deserialize(aReader);
    AllActorValues.Deserialize(aReader);
    if (!AllActorValues.Valid())
        return;
    CurrentInventory.Deserialize(aReader);
    ActionsToReplay.Deserialize(aReader);
    OwnershipEpoch = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
    Owner = Serialization::ReadBool(aReader);
    IsDead = Serialization::ReadBool(aReader);
    DiedInSession = Serialization::ReadBool(aReader);
    IsWeaponDrawn = Serialization::ReadBool(aReader);
    Elsewhere = Serialization::ReadBool(aReader);
    LeveledNpcPickId.Deserialize(aReader);
    Taken.Deserialize(aReader);
    Beside = Serialization::ReadBool(aReader);
    Fell = Serialization::ReadBool(aReader);
    KillerPlayerId = Serialization::ReadVarInt(aReader) & 0xFFFFFFFF;
}
